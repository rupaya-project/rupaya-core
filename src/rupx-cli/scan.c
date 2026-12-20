#include "scan.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "json.h"
#include "paystate.h"
#include "rupx/block.h"
#include "rupx/error.h"
#include "rupx/hash.h"
#include "rupx/silentpay.h"
#include "templates.h"

#define POOL_TXS 25000
#define POOL_IO 30000

typedef struct {
    rupx_tx *txs;
    rupx_txin *ins;
    rupx_txout *outs;
} pools;

static int pools_get(pools *p) {
    if (!p->txs) {
        p->txs = malloc(POOL_TXS * sizeof *p->txs);
        p->ins = malloc(POOL_IO * sizeof *p->ins);
        p->outs = malloc(POOL_IO * sizeof *p->outs);
    }
    return p->txs && p->ins && p->outs ? RUPX_OK : RUPX_ERR_IO;
}

static rupx_wcoin *add_coin(rupx_wallet *w, const uint8_t txid[32], uint32_t index, const rupx_txout *o, uint8_t kind,
                     const uint8_t tweak[32], uint32_t height, uint8_t coinbase) {
    rupx_wcoin *c;
    if ((c = rupx_wallet_find_coin(w, txid, index))) return c; /* already known */
    if (!(c = rupx_wallet_add_coin(w))) return NULL;
    memcpy(c->txid, txid, 32);
    c->index = index;
    c->amount = o->amount;
    c->kind = kind;
    if (tweak) memcpy(c->tweak, tweak, 32);
    memcpy(c->x, o->payload, 32);
    c->height = height;
    c->is_coinbase = coinbase;
    c->state = RUPX_COIN_UNSPENT;
    return c;
}

/* An HTLC claim's witness is [sig, preimage, 0x01, script]: keep a preimage that matches the hash. */
static void learn_preimage(rupx_wallet *w, const rupx_wcoin *c, const rupx_tx *tx, size_t in) {
    rupx_warr *a = rupx_wallet_find_arr(w, c->x);
    rupx_tpl t;
    const uint8_t *pre;
    size_t plen;
    uint8_t hsh[32];
    if (!a || a->has_preimage || rupx_tpl_parse(a->script, a->script_len, &t) || t.kind != RUPX_TPL_HTLC) return;
    if (rupx_tx_witness_item(tx, in, 1, &pre, &plen) || plen != 32) return;
    rupx_sha256(pre, 32, hsh);
    if (memcmp(hsh, t.hash, 32) != 0) return;
    memcpy(a->preimage, pre, 32);
    a->has_preimage = 1;
}

/* Our pending transactions that share an input with tx (but are not tx) have lost: FAILED. */
static void fail_conflicts(rupx_wallet *w, const rupx_tx *tx, const uint8_t txid[32]) {
    static rupx_txin in[RUPX_MAX_TX_IO];
    static rupx_txout out[RUPX_MAX_TX_IO];
    size_t h, i, j;
    for (h = 0; h < w->n_hist; h++) {
        rupx_whist *e = &w->hist[h];
        rupx_tx mine;
        int conflict = 0;
        if (!e->outgoing || e->state == RUPX_PAY_CONFIRMED || e->state == RUPX_PAY_FAILED || !e->raw ||
            memcmp(e->txid, txid, 32) == 0)
            continue;
        if (rupx_tx_parse(&mine, e->raw, e->raw_len, in, RUPX_MAX_TX_IO, out, RUPX_MAX_TX_IO)) continue;
        for (i = 0; i < mine.n_in && !conflict; i++)
            for (j = 0; j < tx->n_in; j++)
                if (mine.in[i].prev_index == tx->in[j].prev_index &&
                    memcmp(mine.in[i].prev_txid, tx->in[j].prev_txid, 32) == 0)
                    conflict = 1;
        if (conflict) rupx_pay_fail(w, e);
    }
}

int rupx_wallet_scan_block(rupx_wallet *w, const uint8_t *block, size_t len, uint32_t height,
                           const uint8_t *tweaks, size_t n_tweaks) {
    static pools p;
    rupx_block b;
    size_t i, j, t;
    int err;
    if ((err = pools_get(&p)) ||
        (err = rupx_block_parse(&b, block, len, p.txs, POOL_TXS, p.ins, POOL_IO, p.outs, POOL_IO)))
        return err;
    /* §7.5: raise deposit_used for every deposit this block pays before adding coins, so a payment to
     * index k+1000 that comes before one to k in the block is inside the widened window. */
    if (!w->watch_only) {
        uint32_t before, di;
        do {
            before = w->deposit_used;
            for (i = 0; i < b.n_tx; i++)
                for (j = 0; j < b.txs[i].n_out; j++)
                    if (b.txs[i].out[j].type == RUPX_PAY_KEY) rupx_wallet_deposit_find(w, b.txs[i].out[j].payload, &di);
        } while (w->deposit_used != before);
    }
    for (i = 0; i < b.n_tx; i++) {
        const rupx_tx *tx = &b.txs[i];
        uint8_t txid[32];
        uint64_t received = 0, spent = 0;
        rupx_whist *h;
        rupx_txid(tx, txid);

        /* 1. Our coins spent by this transaction. Arrangement coins are shared, so they never count
         * toward our balance; an HTLC claim reveals the preimage the other side of a swap needs. */
        for (j = 0; j < tx->n_in && !tx->is_coinbase; j++) {
            rupx_wcoin *c = rupx_wallet_find_coin(w, tx->in[j].prev_txid, tx->in[j].prev_index);
            if (c && c->state != RUPX_COIN_SPENT) {
                c->state = RUPX_COIN_SPENT;
                if (c->kind == RUPX_COIN_SCRIPT) learn_preimage(w, c, tx, j);
                else spent += c->amount;
            }
        }
        if (!tx->is_coinbase) fail_conflicts(w, tx, txid);

        /* 2a. Payments to our key address, and to arrangements we watch (any transaction). */
        for (j = 0; j < tx->n_out; j++) {
            const rupx_txout *o = &tx->out[j];
            uint32_t pqi;
            if (o->type == RUPX_PAY_KEY && !w->watch_only && memcmp(o->payload, w->keys.arrange_x, 32) == 0) {
                add_coin(w, txid, (uint32_t)j, o, RUPX_COIN_KEY, NULL, height, tx->is_coinbase);
                received += o->amount;
            } else if (o->type == RUPX_PAY_KEY && !w->watch_only && rupx_wallet_swap_find(w, o->payload, &pqi)) {
                rupx_wcoin *nc = add_coin(w, txid, (uint32_t)j, o, RUPX_COIN_SWAP, NULL, height, tx->is_coinbase);
                if (!nc) return RUPX_ERR_IO; /* §7.2: a claim or refund paid to one of our swap keys */
                nc->tweak[0] = (uint8_t)pqi; nc->tweak[1] = (uint8_t)(pqi >> 8);
                nc->tweak[2] = (uint8_t)(pqi >> 16); nc->tweak[3] = (uint8_t)(pqi >> 24);
                received += o->amount;
            } else if (o->type == RUPX_PAY_KEY && !w->watch_only && rupx_wallet_deposit_find(w, o->payload, &pqi)) {
                rupx_wcoin *nc = add_coin(w, txid, (uint32_t)j, o, RUPX_COIN_DEPOSIT, NULL, height, tx->is_coinbase);
                if (!nc) return RUPX_ERR_IO; /* §7.5: paid to one of our deposit keys */
                nc->tweak[0] = (uint8_t)pqi; nc->tweak[1] = (uint8_t)(pqi >> 8);
                nc->tweak[2] = (uint8_t)(pqi >> 16); nc->tweak[3] = (uint8_t)(pqi >> 24);
                received += o->amount;
            } else if (o->type == RUPX_PAY_SCRIPT && rupx_wallet_find_arr(w, o->payload)) {
                add_coin(w, txid, (uint32_t)j, o, RUPX_COIN_SCRIPT, NULL, height, tx->is_coinbase);
            } else if (o->type == RUPX_PAY_PQ) {
                rupx_wcoin *nc;
                /* §9.5 look-ahead, derived lazily (keygen is slow): a wallet with no savings never pays for it.
                 * shortcut: an output paying index k+20 seen before one paying k in the same block is missed
                 * until a rescan; upgrade if that ordering ever matters. */
                if (!w->watch_only && /* watch-only: only the imported keys, it has no seed to look ahead with */
                    rupx_wallet_pq_extend(w, w->pq_used + RUPX_PQ_GAP > w->pq_next ? w->pq_used + RUPX_PQ_GAP : w->pq_next))
                    return RUPX_ERR_IO; /* 20 past the highest paid key, and every key handed out */
                if (!rupx_wallet_pq_find(w, o->payload, &pqi)) continue;
                nc = add_coin(w, txid, (uint32_t)j, o, RUPX_COIN_PQ, NULL, height, tx->is_coinbase);
                if (!nc) return RUPX_ERR_IO;
                nc->tweak[0] = (uint8_t)pqi; nc->tweak[1] = (uint8_t)(pqi >> 8);
                nc->tweak[2] = (uint8_t)(pqi >> 16); nc->tweak[3] = (uint8_t)(pqi >> 24);
                if (pqi >= w->pq_used) w->pq_used = pqi + 1; /* never lowered, not even by a reorg */
                if (w->pq_used > w->pq_next) w->pq_next = w->pq_used;
                received += o->amount;
            }
        }
        /* 2b. Payments to us: coinbase to the mining key, or silent payments found via the tweak. */
        if (w->watch_only) {
            /* no pocket keys: savings only */
        } else if (tx->is_coinbase) {
            for (j = 0; j < tx->n_out; j++)
                if (tx->out[j].type == RUPX_PAY_KEY && memcmp(tx->out[j].payload, w->keys.mining_x, 32) == 0) {
                    add_coin(w, txid, (uint32_t)j, &tx->out[j], RUPX_COIN_MINING, NULL, height, 1);
                    received += tx->out[j].amount;
                }
        } else {
            for (t = 0; t < n_tweaks; t++) {
                const uint8_t *rec = tweaks + 65 * t;
                uint8_t S[33];
                uint32_t k;
                if (memcmp(rec, txid, 32) != 0) continue;
                if (rupx_sp_shared_recv(w->keys.scan, rec + 32, S) != RUPX_OK) break;
                for (k = 0;; k++) { /* §9.4: stop at the first k with no matching output */
                    uint8_t x[32], tk[32];
                    int found = 0;
                    if (rupx_sp_output(S, k, w->keys.B_spend, x, tk) != RUPX_OK) break;
                    for (j = 0; j < tx->n_out; j++)
                        if (tx->out[j].type == RUPX_PAY_KEY && memcmp(tx->out[j].payload, x, 32) == 0) {
                            add_coin(w, txid, (uint32_t)j, &tx->out[j], RUPX_COIN_SP, tk, height, 0);
                            received += tx->out[j].amount;
                            found = 1;
                        }
                    if (!found) break;
                }
                break;
            }
        }

        /* 3. History. */
        if ((h = rupx_wallet_find_hist(w, txid))) {
            rupx_pay_confirm(h, height);
        } else if (received || spent) {
            if (!(h = rupx_wallet_add_hist(w))) return RUPX_ERR_IO;
            memcpy(h->txid, txid, 32);
            h->outgoing = spent > 0;
            h->delta = (int64_t)received - (int64_t)spent;
            rupx_pay_confirm(h, height);
        }
    }
    return RUPX_OK;
}

static char *call1(rupx_rpc_fn rpc, const char *method, const char *arg) {
    const char *argv[2];
    argv[0] = method;
    argv[1] = arg;
    return rpc(arg ? 2 : 1, argv);
}

/* Forget everything derived from blocks above `height` so it can be rescanned. */
static void rewind_to(rupx_wallet *w, uint32_t height) {
    size_t i, k = 0;
    for (i = 0; i < w->n_coins; i++)
        if (w->coins[i].height <= height) w->coins[k++] = w->coins[i];
    w->n_coins = k;
    for (i = 0, k = 0; i < w->n_hist; i++) {
        rupx_whist *h = &w->hist[i];
        if (h->state == RUPX_PAY_CONFIRMED && h->height > height) {
            if (!h->outgoing || !h->raw) { free(h->raw); continue; } /* received: will be found again */
            h->state = RUPX_PAY_SEEN;                                 /* ours: back to unconfirmed */
        }
        w->hist[k++] = *h;
    }
    w->n_hist = k;
    /* Coins spent only by now-unconfirmed transactions become pending again. */
    for (i = 0; i < w->n_coins; i++)
        if (w->coins[i].state == RUPX_COIN_SPENT) w->coins[i].state = RUPX_COIN_PENDING;
    w->scan_height = height;
}

void rupx_wallet_rescan(rupx_wallet *w) {
    rewind_to(w, w->birth_height ? w->birth_height - 1 : 0);
}

int rupx_wallet_sync(rupx_wallet *w, rupx_rpc_fn rpc, uint32_t *tip_out) {
    char *reply, num[16];
    uint64_t tip;
    uint32_t h;
    static uint8_t block[RUPX_MAX_BLOCK_SIZE];
    int err = RUPX_OK;

    if (!(reply = call1(rpc, "getinfo", NULL))) return RUPX_ERR_IO;
    if (!rupx_json_uint(reply, "height", &tip)) { free(reply); return RUPX_ERR_IO; }
    free(reply);
    *tip_out = (uint32_t)tip;

    /* Reorg check: is our last scanned block still on the node's chain? */
    if (w->scan_height >= w->birth_height && w->scan_height > 0) {
        char *hash;
        uint8_t got[32];
        snprintf(num, sizeof num, "%u", w->scan_height);
        reply = call1(rpc, "getblockhash", num);
        hash = reply ? rupx_json_str(reply, "result", NULL) : NULL;
        if (!hash || rupx_unhex(hash, got, 32) != 32 || memcmp(got, w->scan_hash, 32) != 0) {
            uint32_t back = w->birth_height ? w->birth_height - 1 : 0;
            if (w->scan_height > tip || hash) rewind_to(w, back); /* simple and safe: rescan from birth */
        }
        free(hash);
        free(reply);
    }

    for (h = w->scan_height + 1; h <= tip && err == RUPX_OK; h++) {
        char *hash = NULL, *bhex = NULL, *treply = NULL;
        uint8_t *tw = NULL;
        size_t n_tw = 0, cap_tw = 0;
        long blen;
        const char *cur;
        snprintf(num, sizeof num, "%u", h);
        if (!(reply = call1(rpc, "getblockhash", num)) || !(hash = rupx_json_str(reply, "result", NULL))) {
            err = RUPX_ERR_IO;
        } else {
            free(reply);
            reply = call1(rpc, "getblock", hash);
            bhex = reply ? rupx_json_str(reply, "result", NULL) : NULL;
            treply = call1(rpc, "gettweaks", num);
            if (!bhex || !treply || (blen = rupx_unhex(bhex, block, sizeof block)) < 0) {
                err = RUPX_ERR_IO;
            } else {
                char *tx, *tweak;
                cur = treply;
                while ((tx = rupx_json_str(treply, "txid", &cur)) && (tweak = rupx_json_str(treply, "tweak", &cur))) {
                    if (n_tw == cap_tw) {
                        uint8_t *nt = realloc(tw, (cap_tw = cap_tw * 2 + 16) * 65);
                        if (!nt) { free(tx); free(tweak); err = RUPX_ERR_IO; break; }
                        tw = nt;
                    }
                    if (rupx_unhex(tx, tw + 65 * n_tw, 32) == 32 && rupx_unhex(tweak, tw + 65 * n_tw + 32, 33) == 33) n_tw++;
                    free(tx);
                    free(tweak);
                }
                if (!err) err = rupx_wallet_scan_block(w, block, (size_t)blen, h, tw, n_tw);
                if (!err) {
                    w->scan_height = h;
                    rupx_unhex(hash, w->scan_hash, 32);
                }
            }
        }
        free(reply);
        free(hash);
        free(bhex);
        free(treply);
        free(tw);
        reply = NULL;
    }

    /* Our unconfirmed transactions that the node holds are SEEN_BY_NETWORK. */
    if (!err && (reply = call1(rpc, "getrawmempool", NULL))) {
        size_t i;
        for (i = 0; i < w->n_hist; i++) {
            char hex[65];
            rupx_tohex(w->hist[i].txid, 32, hex);
            if (w->hist[i].state == RUPX_PAY_SIGNED_OFFLINE && strstr(reply, hex)) rupx_pay_seen(&w->hist[i]);
            /* Sent, unconfirmed and gone from the node (it restarted, or dropped it): offer it again.
             * If its coins were spent elsewhere the node refuses it, and the block scan marks it FAILED. */
            else if (w->hist[i].state == RUPX_PAY_SEEN && w->hist[i].outgoing && w->hist[i].raw &&
                     !strstr(reply, hex)) {
                char *raw = malloc(2 * w->hist[i].raw_len + 1);
                if (raw) {
                    rupx_tohex(w->hist[i].raw, w->hist[i].raw_len, raw);
                    free(call1(rpc, "sendrawtransaction", raw));
                    free(raw);
                }
            }
        }
        free(reply);
    }
    return err;
}
