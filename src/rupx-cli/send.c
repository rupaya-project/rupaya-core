#include "send.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "memzero.h"
#include "rupx/error.h"
#include "rupx/schnorr.h"
#include "rupx/silentpay.h"
#include "rupx/slhdsa.h"
#include "rupx/tx.h"
#include "rupx/tx_validate.h"

static int mature(const rupx_wcoin *c, uint32_t tip) {
    return !c->is_coinbase || (uint64_t)c->height + RUPX_COINBASE_MATURITY <= (uint64_t)tip + 1;
}

uint64_t rupx_wallet_balance(const rupx_wallet *w, uint32_t tip, int pocket, uint64_t *spendable, uint64_t *pending) {
    uint64_t total = 0;
    size_t i;
    *spendable = *pending = 0;
    for (i = 0; i < w->n_coins; i++) {
        const rupx_wcoin *c = &w->coins[i];
        if (c->kind == RUPX_COIN_SCRIPT) continue; /* shared: shown per arrangement, not as our balance */
        if ((c->kind == RUPX_COIN_PQ) != (pocket == RUPX_POCKET_SAVINGS)) continue;
        if (c->state == RUPX_COIN_UNSPENT) {
            total += c->amount;
            if (mature(c, tip)) *spendable += c->amount;
        } else if (c->state == RUPX_COIN_PENDING) {
            *pending += c->amount;
        }
    }
    return total;
}

/* Upper bound on the serialized size (5-byte sequences, 9-byte amounts): the fee never undershoots. */
uint64_t rupx_send_size_bound(size_t n_in, size_t n_pq_in, size_t n_out) {
    /* witness: Schnorr 1 + 1 + 64; savings 1 + 3 (item length varint) + the 7,856-byte SLH-DSA signature */
    return 1 + 1 + n_in * (32 + 5 + 5) + 1 + n_out * (9 + 1 + 32) + 1 + (n_in - n_pq_in) * (1 + 1 + 64) +
           n_pq_in * (1 + 3 + RUPX_SLHDSA_SIG_LEN);
}

static int coin_secret(const rupx_wallet *w, const rupx_wcoin *c, uint8_t d[32]) {
    if (c->kind == RUPX_COIN_MINING || c->kind == RUPX_COIN_KEY) {
        memcpy(d, c->kind == RUPX_COIN_KEY ? w->keys.arrange : w->keys.mining, 32);
        return RUPX_OK;
    }
    if (c->kind == RUPX_COIN_SWAP || c->kind == RUPX_COIN_DEPOSIT) {
        uint32_t i = (uint32_t)c->tweak[0] | (uint32_t)c->tweak[1] << 8 | (uint32_t)c->tweak[2] << 16 | (uint32_t)c->tweak[3] << 24;
        return c->kind == RUPX_COIN_SWAP ? rupx_wallet_swap_secret(w, i, d) : rupx_wallet_deposit_secret(w, i, d);
    }
    return rupx_sp_spend_key(w->keys.spend, c->tweak, d);
}

static int random32(uint8_t out[32]) {
    FILE *f = fopen("/dev/urandom", "rb");
    size_t n = f ? fread(out, 1, 32, f) : 0;
    if (f) fclose(f);
    return n == 32;
}

int rupx_wallet_send(rupx_wallet *w, const rupx_recipient *to, size_t n_to, uint64_t fee_rate, uint32_t tip,
                     const uint8_t **raw, size_t *raw_len, uint8_t txid[32], uint64_t *fee_out, int pocket) {
    rupx_wcoin *sel[RUPX_MAX_SEND_INPUTS];
    rupx_recipient outs[17];
    uint8_t secrets[RUPX_MAX_SEND_INPUTS][32], ops[RUPX_MAX_SEND_INPUTS][36], keys[RUPX_MAX_SEND_INPUTS][32];
    uint8_t ih[32], tweak[33], *buf = NULL;
    uint64_t total_out = 0, total_in = 0, fee = 0;
    size_t n_sel = 0, n_out, i, j, cap;
    rupx_writer wr;
    rupx_whist *h;
    int err = RUPX_OK;
    const int sav = pocket == RUPX_POCKET_SAVINGS;
    uint32_t change_idx = 0;

    if (n_to == 0 || n_to > 16) return RUPX_ERR_RANGE;
    for (i = 0; i < n_to; i++) {
        if (to[i].amount == 0 || to[i].amount > RUPX_MAX_SUPPLY) return RUPX_ERR_AMOUNT_RANGE;
        total_out += to[i].amount;
        if (sav && to[i].dest.kind == RUPX_DEST_SP) return RUPX_ERR_BAD_ADDRESS; /* §7.4: no Schnorr input to derive from */
    }
    /* Largest mature unspent coins first, until amount + fee (with change) is covered. */
    while (n_sel < RUPX_MAX_SEND_INPUTS) {
        rupx_wcoin *best = NULL;
        for (i = 0; i < w->n_coins; i++) {
            rupx_wcoin *c = &w->coins[i];
            int taken = 0;
            for (j = 0; j < n_sel; j++) taken |= sel[j] == c;
            if (!taken && c->kind != RUPX_COIN_SCRIPT && (c->kind == RUPX_COIN_PQ) == sav && c->state == RUPX_COIN_UNSPENT && mature(c, tip) &&
                (!best || c->amount > best->amount))
                best = c;
        }
        if (!best) break;
        sel[n_sel++] = best;
        total_in += best->amount;
        fee = fee_rate * rupx_send_size_bound(n_sel, sav ? n_sel : 0, n_to + 1);
        if (total_in >= total_out + fee) break;
    }
    if (total_in < total_out + fee) return RUPX_ERR_INSUFFICIENT_FUNDS;

    memcpy(outs, to, n_to * sizeof *to);
    n_out = n_to;
    if (total_in - total_out - fee >= RUPX_DUST) { /* change to our own silent-payment address, or a fresh savings key */
        memset(&outs[n_out].dest, 0, sizeof outs[n_out].dest);
        if (sav) {
            change_idx = rupx_wallet_pq_issue_index(w); /* inside the gap limit, so a restore finds the change */
            if ((err = rupx_wallet_pq_extend(w, change_idx + 1))) goto done; /* cache must cover pq_next */
            outs[n_out].dest.kind = RUPX_DEST_PQ;
            memcpy(outs[n_out].dest.payload, w->pq_pk[change_idx], 32);
        } else {
            memcpy(outs[n_out].dest.B_scan, w->keys.B_scan, 33);
            memcpy(outs[n_out].dest.B_spend, w->keys.B_spend, 33);
        }
        outs[n_out++].amount = total_in - total_out - fee;
    } else {
        fee = total_in - total_out; /* dust change becomes fee */
    }

    for (i = 0; i < n_sel && !sav; i++) {
        if ((err = coin_secret(w, sel[i], secrets[i]))) goto done;
        memcpy(keys[i], sel[i]->x, 32);
        memcpy(ops[i], sel[i]->txid, 32);
        ops[i][32] = (uint8_t)sel[i]->index; ops[i][33] = (uint8_t)(sel[i]->index >> 8);
        ops[i][34] = (uint8_t)(sel[i]->index >> 16); ops[i][35] = (uint8_t)(sel[i]->index >> 24);
    }
    if (!sav && (err = rupx_sp_tweak((const uint8_t(*)[36])ops, n_sel, (const uint8_t(*)[32])keys, n_sel, ih, tweak))) goto done;

    cap = (size_t)rupx_send_size_bound(n_sel, sav ? n_sel : 0, n_out) + 16;
    if (!(buf = malloc(cap))) { err = RUPX_ERR_IO; goto done; }
    rupx_writer_init(&wr, buf, cap);
    rupx_write_varint(&wr, 1);
    rupx_write_varint(&wr, n_sel);
    for (i = 0; i < n_sel; i++) {
        rupx_write_raw(&wr, sel[i]->txid, 32);
        rupx_write_varint(&wr, sel[i]->index);
        rupx_write_varint(&wr, 0); /* sequence 0: no relative lock, 1 byte */
    }
    rupx_write_varint(&wr, n_out);
    for (i = 0; i < n_out; i++) {
        uint8_t S[33], x[32], tk[32];
        uint32_t k = 0;
        if (outs[i].dest.kind != RUPX_DEST_SP) { /* §7.4: a plain key or an arrangement script */
            rupx_write_varint(&wr, outs[i].amount);
            rupx_write_u8(&wr, rupx_dest_output_type(outs[i].dest.kind));
            rupx_write_raw(&wr, outs[i].dest.payload, 32);
            continue;
        }
        for (j = 0; j < i; j++) /* §9.3 per-recipient k */
            k += outs[j].dest.kind == RUPX_DEST_SP && memcmp(outs[j].dest.B_scan, outs[i].dest.B_scan, 33) == 0;
        if ((err = rupx_sp_shared_send((const uint8_t(*)[32])secrets, n_sel, ih, outs[i].dest.B_scan, S)) ||
            (err = rupx_sp_output(S, k, outs[i].dest.B_spend, x, tk)))
            goto done;
        rupx_write_varint(&wr, outs[i].amount);
        rupx_write_u8(&wr, RUPX_PAY_KEY);
        rupx_write_raw(&wr, x, 32);
    }
    rupx_write_varint(&wr, 0);
    for (i = 0; i < n_sel; i++) {
        uint8_t zero[64] = {0};
        rupx_write_varint(&wr, 1);
        if (sav) { /* one item of exactly RUPX_SLHDSA_SIG_LEN bytes, signed in place below */
            rupx_write_varint(&wr, RUPX_SLHDSA_SIG_LEN);
            for (j = 0; j < RUPX_SLHDSA_SIG_LEN / 64; j++) rupx_write_raw(&wr, zero, 64);
            rupx_write_raw(&wr, zero, RUPX_SLHDSA_SIG_LEN % 64);
        } else {
            rupx_write_bytes(&wr, zero, 64);
        }
    }
    if (wr.err) { err = RUPX_ERR_BUFFER_FULL; goto done; }

    {
        static rupx_txin tin[RUPX_MAX_SEND_INPUTS];
        static rupx_txout tout[17];
        rupx_txout spent[RUPX_MAX_SEND_INPUTS];
        rupx_tx tx;
        if ((err = rupx_tx_parse(&tx, buf, wr.len, tin, RUPX_MAX_SEND_INPUTS, tout, 17))) goto done;
        for (i = 0; i < n_sel; i++) {
            spent[i].amount = sel[i]->amount;
            spent[i].type = sav ? RUPX_PAY_PQ : RUPX_PAY_KEY;
            spent[i].payload = sel[i]->x;
            spent[i].payload_len = 32;
        }
        for (i = 0; i < n_sel && sav; i++) {
            uint8_t sh[32], pk[32], sk[64], sig[RUPX_SLHDSA_SIG_LEN];
            const uint8_t *item;
            size_t item_len;
            uint32_t idx = (uint32_t)sel[i]->tweak[0] | (uint32_t)sel[i]->tweak[1] << 8 | (uint32_t)sel[i]->tweak[2] << 16 |
                           (uint32_t)sel[i]->tweak[3] << 24;
            rupx_sighash(&tx, spent, i, sh);
            err = rupx_keys_pq(&w->keys, idx, pk, sk);
            if (!err && memcmp(pk, sel[i]->x, 32) != 0) err = RUPX_ERR_INVALID_KEY;
            if (!err) {
                rupx_slhdsa_sign(sk, sh, 32, sig);
                err = rupx_tx_witness_item(&tx, i, 0, &item, &item_len); /* the zero-filled item written above */
                if (!err) memcpy(buf + (item - tx.raw), sig, RUPX_SLHDSA_SIG_LEN);
            }
            memzero(sk, sizeof sk);
            if (err) goto done;
        }
        for (i = 0; i < n_sel && !sav; i++) {
            uint8_t sh[32], sig[64], pk[32], aux[32];
            rupx_sighash(&tx, spent, i, sh);
            if (!random32(aux) || (err = rupx_schnorr_sign(sig, pk, sh, secrets[i], aux))) { err = err ? err : RUPX_ERR_IO; goto done; }
            if (memcmp(pk, sel[i]->x, 32) != 0) { err = RUPX_ERR_INVALID_KEY; goto done; } /* key must own the coin */
            memcpy(buf + tx.base_len + i * 66 + 2, sig, 64);
        }
        rupx_txid(&tx, txid);
    }

    if (!(h = rupx_wallet_add_hist(w))) { err = RUPX_ERR_IO; goto done; }
    memcpy(h->txid, txid, 32);
    h->state = RUPX_PAY_SIGNED_OFFLINE;
    h->outgoing = 1;
    h->delta = -(int64_t)(total_out + fee);
    h->fee = fee;
    h->raw = buf;
    h->raw_len = wr.len;
    buf = NULL;
    for (i = 0; i < n_sel; i++) sel[i]->state = RUPX_COIN_PENDING;
    if (sav && n_out > n_to && change_idx == w->pq_next) w->pq_next = change_idx + 1; /* cache already covers it (extended above); scanner extends lazily */
    *raw = h->raw;
    *raw_len = h->raw_len;
    *fee_out = fee;
done:
    memzero(secrets, sizeof secrets);
    free(buf);
    return err;
}
