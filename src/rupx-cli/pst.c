#include "pst.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "rupx/error.h"
#include "rupx/schnorr.h"

static const uint8_t MAGIC[4] = {'R', 'P', 'S', 'T'};

int rupx_pst_tx(const rupx_pst *p, rupx_tx *tx, rupx_txin *in, rupx_txout *out) {
    return rupx_tx_parse(tx, p->tx, p->tx_len, in, RUPX_PST_MAX_IN, out, RUPX_PST_MAX_OUT + 1);
}

static int sighash_of(const rupx_pst *p, size_t i, uint8_t sh[32]) {
    static rupx_txin in[RUPX_PST_MAX_IN];
    static rupx_txout out[RUPX_PST_MAX_OUT + 1];
    rupx_txout spent[RUPX_PST_MAX_IN];
    rupx_tx tx;
    size_t k;
    int err;
    if ((err = rupx_pst_tx(p, &tx, in, out))) return err;
    for (k = 0; k < p->n_in; k++) {
        spent[k].amount = p->in[k].amount;
        spent[k].type = RUPX_PAY_SCRIPT;
        spent[k].payload = p->in[k].payload;
        spent[k].payload_len = 32;
    }
    rupx_sighash(&tx, spent, i, sh);
    return RUPX_OK;
}

static int is_signer(const rupx_pst_in *in, const uint8_t pk[32]) {
    const uint8_t(*keys)[32];
    size_t needed, n = rupx_tpl_signers(&in->tpl, in->path, &keys, &needed), i;
    for (i = 0; i < n; i++)
        if (memcmp(keys[i], pk, 32) == 0) return 1;
    return 0;
}

static const rupx_pst_sig *find_sig(const rupx_pst_in *in, const uint8_t pk[32]) {
    size_t i;
    for (i = 0; i < in->n_sigs; i++)
        if (memcmp(in->sigs[i].pk, pk, 32) == 0) return &in->sigs[i];
    return NULL;
}

/* Verified add: the signer must belong to the path and the signature must be valid. */
static int add_sig(rupx_pst *p, size_t i, const uint8_t pk[32], const uint8_t sig[64]) {
    rupx_pst_in *in = &p->in[i];
    uint8_t sh[32];
    int err;
    if (find_sig(in, pk)) return RUPX_OK;
    if (!is_signer(in, pk) || in->n_sigs == RUPX_TPL_MAX_KEYS) return RUPX_ERR_INVALID_KEY;
    if ((err = sighash_of(p, i, sh))) return err;
    if (rupx_schnorr_verify(sig, sh, pk) != RUPX_OK) return RUPX_ERR_INVALID_SIG;
    memcpy(in->sigs[in->n_sigs].pk, pk, 32);
    memcpy(in->sigs[in->n_sigs++].sig, sig, 64);
    return RUPX_OK;
}

int rupx_pst_build(rupx_pst *p, const uint8_t *script, size_t script_len, int path, const uint8_t *preimage,
                   const rupx_pst_coin *coins, size_t n_coins, const rupx_pst_out *outs, size_t n_outs,
                   const rupx_pst_out *change_to, uint64_t fee_rate, uint64_t dust, uint64_t *fee_out) {
    rupx_tpl t;
    rupx_writer w;
    uint8_t hash[32];
    uint64_t total_in = 0, total_out = 0, fee, change;
    size_t i, bound;
    int err;
    memset(p, 0, sizeof *p);
    if (n_coins == 0 || n_coins > RUPX_PST_MAX_IN || n_outs > RUPX_PST_MAX_OUT || script_len > RUPX_TPL_MAX_SCRIPT)
        return RUPX_ERR_RANGE;
    if ((err = rupx_tpl_parse(script, script_len, &t))) return err;
    if (!rupx_tpl_path_valid(&t, path) || (path == RUPX_PATH_CLAIM && !preimage)) return RUPX_ERR_RANGE;
    rupx_script_hash(script, script_len, hash);
    for (i = 0; i < n_coins; i++) total_in += coins[i].amount;
    for (i = 0; i < n_outs; i++) total_out += outs[i].amount;
    /* Fee from an upper bound on the final size: 5-byte varints, 9-byte amounts, full witnesses. */
    bound = 1 + 1 + n_coins * (32 + 5 + 5) + 1 + (n_outs + 1) * (9 + 1 + 32) + 5 +
            n_coins * rupx_tpl_witness_bound(&t, path, script_len);
    fee = fee_rate * bound;
    if (total_in < total_out + fee) return RUPX_ERR_INSUFFICIENT_FUNDS;
    change = total_in - total_out - fee;
    if (change < dust) {
        fee += change;
        change = 0;
    }
    if (n_outs == 0 && change == 0) return RUPX_ERR_INSUFFICIENT_FUNDS; /* nothing would be left to pay */
    bound += 16;
    if (!(p->tx = malloc(bound))) return RUPX_ERR_IO;
    rupx_writer_init(&w, p->tx, bound);
    rupx_write_varint(&w, 1);
    rupx_write_varint(&w, n_coins);
    for (i = 0; i < n_coins; i++) {
        rupx_write_raw(&w, coins[i].txid, 32);
        rupx_write_varint(&w, coins[i].index);
        rupx_write_varint(&w, rupx_tpl_sequence(&t, path));
    }
    rupx_write_varint(&w, n_outs + (change ? 1 : 0));
    for (i = 0; i < n_outs; i++) {
        rupx_write_varint(&w, outs[i].amount);
        rupx_write_u8(&w, outs[i].type);
        rupx_write_raw(&w, outs[i].payload, 32);
    }
    if (change) { /* by default the rest stays in the arrangement (for inheritance: a fresh clock) */
        rupx_write_varint(&w, change);
        rupx_write_u8(&w, change_to ? change_to->type : RUPX_PAY_SCRIPT);
        rupx_write_raw(&w, change_to ? change_to->payload : hash, 32);
    }
    rupx_write_varint(&w, rupx_tpl_locktime(&t, path));
    for (i = 0; i < n_coins; i++) rupx_write_varint(&w, 0); /* empty witnesses */
    if (w.err) { rupx_pst_free(p); return RUPX_ERR_BUFFER_FULL; }
    p->tx_len = w.len;
    p->n_in = n_coins;
    for (i = 0; i < n_coins; i++) {
        rupx_pst_in *in = &p->in[i];
        in->amount = coins[i].amount;
        memcpy(in->payload, hash, 32);
        memcpy(in->script, script, script_len);
        in->script_len = script_len;
        in->tpl = t;
        in->path = path;
        if (preimage) {
            in->has_preimage = 1;
            memcpy(in->preimage, preimage, 32);
        }
    }
    *fee_out = fee;
    return RUPX_OK;
}

int rupx_pst_serialize(const rupx_pst *p, uint8_t **out, size_t *len) {
    size_t cap = 16 + p->tx_len + p->n_in * (10 + 1 + 32 + 3 + RUPX_TPL_MAX_SCRIPT + 1 + 33 + 2 + RUPX_TPL_MAX_KEYS * 96), i, k;
    rupx_writer w;
    if (!(*out = malloc(cap))) return RUPX_ERR_IO;
    rupx_writer_init(&w, *out, cap);
    rupx_write_raw(&w, MAGIC, 4);
    rupx_write_u8(&w, 1);
    rupx_write_bytes(&w, p->tx, p->tx_len);
    for (i = 0; i < p->n_in; i++) {
        const rupx_pst_in *in = &p->in[i];
        rupx_write_varint(&w, in->amount);
        rupx_write_u8(&w, RUPX_PAY_SCRIPT);
        rupx_write_raw(&w, in->payload, 32);
        rupx_write_bytes(&w, in->script, in->script_len);
        rupx_write_u8(&w, (uint8_t)in->path);
        rupx_write_bytes(&w, in->preimage, in->has_preimage ? 32 : 0);
        rupx_write_varint(&w, in->n_sigs);
        for (k = 0; k < in->n_sigs; k++) {
            rupx_write_raw(&w, in->sigs[k].pk, 32);
            rupx_write_raw(&w, in->sigs[k].sig, 64);
        }
    }
    if (w.err) { free(*out); *out = NULL; return RUPX_ERR_BUFFER_FULL; }
    *len = w.len;
    return RUPX_OK;
}

int rupx_pst_parse(rupx_pst *p, const uint8_t *buf, size_t len) {
    static rupx_txin tin[RUPX_PST_MAX_IN];
    static rupx_txout tout[RUPX_PST_MAX_OUT + 1];
    rupx_reader r;
    rupx_tx tx;
    uint8_t magic[4], ver, type, path;
    const uint8_t *d;
    size_t dl, i, k;
    uint64_t n;
    int err = RUPX_ERR_RANGE;
    memset(p, 0, sizeof *p);
    rupx_reader_init(&r, buf, len);
    rupx_read_raw(&r, magic, 4);
    rupx_read_u8(&r, &ver);
    if (r.err || memcmp(magic, MAGIC, 4) != 0 || ver != 1) return RUPX_ERR_RANGE;
    if (rupx_read_bytes(&r, 1000000, &d, &dl) || !(p->tx = malloc(dl ? dl : 1))) return RUPX_ERR_RANGE;
    memcpy(p->tx, d, dl);
    p->tx_len = dl;
    if (rupx_tx_parse(&tx, p->tx, p->tx_len, tin, RUPX_PST_MAX_IN, tout, RUPX_PST_MAX_OUT + 1) || tx.is_coinbase) goto bad;
    p->n_in = tx.n_in;
    for (i = 0; i < tx.n_in; i++) {
        rupx_pst_in *in = &p->in[i];
        uint8_t h[32];
        if (tin[i].n_items != 0) goto bad; /* unsigned form only */
        rupx_read_varint(&r, &in->amount);
        rupx_read_u8(&r, &type);
        rupx_read_raw(&r, in->payload, 32);
        if (r.err || type != RUPX_PAY_SCRIPT || rupx_read_bytes(&r, RUPX_TPL_MAX_SCRIPT, &d, &dl)) goto bad;
        memcpy(in->script, d, dl);
        in->script_len = dl;
        rupx_script_hash(in->script, dl, h);
        if (memcmp(h, in->payload, 32) != 0 || rupx_tpl_parse(in->script, dl, &in->tpl)) goto bad;
        rupx_read_u8(&r, &path);
        in->path = path;
        if (r.err || !rupx_tpl_path_valid(&in->tpl, in->path) ||
            tin[i].sequence != rupx_tpl_sequence(&in->tpl, in->path) || rupx_read_bytes(&r, 32, &d, &dl) ||
            (dl != 0 && dl != 32))
            goto bad;
        in->has_preimage = dl == 32;
        if (dl) memcpy(in->preimage, d, 32);
        if (rupx_read_varint(&r, &n) || n > RUPX_TPL_MAX_KEYS) goto bad;
        for (k = 0; k < n; k++) { /* held unverified until every spent amount is known */
            rupx_read_raw(&r, in->sigs[k].pk, 32);
            rupx_read_raw(&r, in->sigs[k].sig, 64);
        }
        in->n_sigs = (size_t)n;
        if (r.err) goto bad;
    }
    for (i = 0; i < p->n_in; i++) { /* now verify each signature against its sighash */
        rupx_pst_sig held[RUPX_TPL_MAX_KEYS];
        size_t nh = p->in[i].n_sigs;
        memcpy(held, p->in[i].sigs, nh * sizeof held[0]);
        p->in[i].n_sigs = 0;
        for (k = 0; k < nh; k++)
            if ((err = add_sig(p, i, held[k].pk, held[k].sig))) goto bad;
    }
    if (rupx_reader_remaining(&r)) goto bad;
    return RUPX_OK;
bad:
    rupx_pst_free(p);
    return err == RUPX_OK || err == RUPX_ERR_RANGE ? RUPX_ERR_RANGE : err;
}

void rupx_pst_free(rupx_pst *p) {
    free(p->tx);
    p->tx = NULL;
    p->tx_len = 0;
    p->n_in = 0;
}

int rupx_pst_sign(rupx_pst *p, const uint8_t seckey[32], size_t *n_signed) {
    size_t i;
    *n_signed = 0;
    for (i = 0; i < p->n_in; i++) {
        uint8_t sh[32], sig[64], pk[32], aux[32] = {0};
        FILE *f;
        int err;
        if ((err = sighash_of(p, i, sh))) return err;
        if ((f = fopen("/dev/urandom", "rb"))) {
            if (fread(aux, 1, 32, f) != 32) memset(aux, 0, 32); /* BIP340 stays safe with zero aux */
            fclose(f);
        }
        if ((err = rupx_schnorr_sign(sig, pk, sh, seckey, aux))) return err;
        if (!is_signer(&p->in[i], pk) || find_sig(&p->in[i], pk)) continue;
        if ((err = add_sig(p, i, pk, sig))) return err;
        (*n_signed)++;
    }
    return RUPX_OK;
}

int rupx_pst_combine(rupx_pst *dst, const rupx_pst *src) {
    size_t i, k;
    int err;
    if (dst->tx_len != src->tx_len || memcmp(dst->tx, src->tx, dst->tx_len) != 0 || dst->n_in != src->n_in)
        return RUPX_ERR_RANGE; /* a different transaction */
    for (i = 0; i < src->n_in; i++) {
        if (src->in[i].path != dst->in[i].path) return RUPX_ERR_RANGE;
        if (src->in[i].has_preimage && !dst->in[i].has_preimage) {
            dst->in[i].has_preimage = 1;
            memcpy(dst->in[i].preimage, src->in[i].preimage, 32);
        }
        for (k = 0; k < src->in[i].n_sigs; k++)
            if ((err = add_sig(dst, i, src->in[i].sigs[k].pk, src->in[i].sigs[k].sig))) return err;
    }
    return RUPX_OK;
}

size_t rupx_pst_missing(const rupx_pst *p) {
    size_t i, missing = 0;
    for (i = 0; i < p->n_in; i++) {
        const uint8_t(*keys)[32];
        size_t needed, n = rupx_tpl_signers(&p->in[i].tpl, p->in[i].path, &keys, &needed), k, have = 0;
        for (k = 0; k < n; k++) have += find_sig(&p->in[i], keys[k]) != NULL;
        if (have < needed) missing += needed - have;
    }
    return missing;
}

static const uint8_t *lookup(void *ctx, const uint8_t pk[32]) {
    const rupx_pst_sig *s = find_sig(ctx, pk);
    return s ? s->sig : NULL;
}

int rupx_pst_finalize(const rupx_pst *p, uint8_t **raw, size_t *len) {
    static rupx_txin tin[RUPX_PST_MAX_IN];
    static rupx_txout tout[RUPX_PST_MAX_OUT + 1];
    rupx_tx tx;
    rupx_writer w;
    size_t cap, i;
    int err;
    if (rupx_pst_missing(p)) return RUPX_ERR_INVALID_SIG;
    if ((err = rupx_tx_parse(&tx, p->tx, p->tx_len, tin, RUPX_PST_MAX_IN, tout, RUPX_PST_MAX_OUT + 1))) return err;
    cap = tx.base_len + p->n_in * (RUPX_TPL_MAX_SCRIPT + 16 + RUPX_TPL_MAX_KEYS * 66 + 40);
    if (!(*raw = malloc(cap))) return RUPX_ERR_IO;
    rupx_writer_init(&w, *raw, cap);
    rupx_write_raw(&w, p->tx, tx.base_len);
    for (i = 0; i < p->n_in && !err; i++) {
        const rupx_pst_in *in = &p->in[i];
        err = rupx_tpl_witness(&in->tpl, in->path, in->script, in->script_len, lookup, (void *)in,
                               in->has_preimage ? in->preimage : NULL, &w);
    }
    if (err || w.err) {
        free(*raw);
        *raw = NULL;
        return err ? err : RUPX_ERR_BUFFER_FULL;
    }
    *len = w.len;
    return RUPX_OK;
}
