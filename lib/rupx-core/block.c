/* SPEC.md §4.1–§4.3, in the order rupx_ref.parse_block checks them. */
#include "rupx/block.h"

#include <string.h>

#include "rupx/error.h"
#include "rupx/hash.h"

static const uint8_t zero32[32];
static const uint8_t witness_tag[4] = {'R', 'P', 'X', 'W'};

int rupx_header_read(rupx_reader *r, rupx_block_header *h) {
    int err;
    if (rupx_reader_remaining(r) < RUPX_HEADER_CORE_LEN) return r->err = RUPX_ERR_TRUNCATED;
    h->core = r->data + r->pos;
    rupx_read_u32(r, &h->version);
    h->prev_hash = r->data + r->pos;
    r->pos += 32;
    h->merkle_root = r->data + r->pos;
    r->pos += 32;
    rupx_read_u64(r, &h->timestamp);
    rupx_read_u32(r, &h->target);
    rupx_read_u64(r, &h->nonce);
    if ((err = rupx_read_u8(r, &h->pow_type))) return err;
    return RUPX_OK;
}

void rupx_block_hash(const rupx_block_header *h, uint8_t out[32]) {
    rupx_tagged_hash("RUPX/block", h->core, RUPX_HEADER_CORE_LEN, out);
}

static void mth(rupx_leaf_fn get_leaf, void *ctx, size_t lo, size_t n, uint8_t out[32]) {
    uint8_t pair[64];
    size_t k = 1;
    if (n == 1) {
        uint8_t leaf[32];
        get_leaf(ctx, lo, leaf);
        rupx_tagged_hash("RUPX/leaf", leaf, 32, out);
        return;
    }
    while (k * 2 < n) k *= 2;
    mth(get_leaf, ctx, lo, k, pair);
    mth(get_leaf, ctx, lo + k, n - k, pair + 32);
    rupx_tagged_hash("RUPX/node", pair, 64, out);
}

void rupx_merkle_root(rupx_leaf_fn get_leaf, void *ctx, size_t n, uint8_t out[32]) {
    mth(get_leaf, ctx, 0, n, out);
}

/* Path for leaf m of the subtree [lo, lo + n): deepest sibling first, as RFC 9162 orders it. */
static size_t path_of(rupx_leaf_fn get_leaf, void *ctx, size_t lo, size_t n, size_t m, uint8_t (*path)[32], size_t cap) {
    size_t k = 1, got;
    if (n == 1) return 0;
    while (k * 2 < n) k *= 2;
    got = m < k ? path_of(get_leaf, ctx, lo, k, m, path, cap) : path_of(get_leaf, ctx, lo + k, n - k, m - k, path, cap);
    if (got == (size_t)-1 || got == cap) return (size_t)-1;
    if (m < k) mth(get_leaf, ctx, lo + k, n - k, path[got]);
    else mth(get_leaf, ctx, lo, k, path[got]);
    return got + 1;
}

size_t rupx_merkle_path(rupx_leaf_fn get_leaf, void *ctx, size_t n, size_t index, uint8_t (*path)[32], size_t cap,
                        int *err) {
    size_t got;
    *err = RUPX_OK;
    if (n == 0 || index >= n) {
        *err = RUPX_ERR_RANGE;
        return 0;
    }
    if ((got = path_of(get_leaf, ctx, 0, n, index, path, cap)) == (size_t)-1) {
        *err = RUPX_ERR_CAPACITY;
        return 0;
    }
    return got;
}

int rupx_merkle_verify(const uint8_t leaf[32], size_t index, size_t n, const uint8_t (*path)[32], size_t len,
                       const uint8_t root[32]) {
    uint8_t r[32], pair[64];
    size_t fn = index, sn, i;
    if (n == 0 || index >= n) return 0;
    sn = n - 1;
    rupx_tagged_hash("RUPX/leaf", leaf, 32, r);
    for (i = 0; i < len; i++) { /* RFC 9162 §2.1.3.2 */
        if (sn == 0) return 0;
        if ((fn & 1) || fn == sn) {
            memcpy(pair, path[i], 32);
            memcpy(pair + 32, r, 32);
            if (!(fn & 1))
                while (!(fn & 1) && fn != 0) {
                    fn >>= 1;
                    sn >>= 1;
                }
        } else {
            memcpy(pair, r, 32);
            memcpy(pair + 32, path[i], 32);
        }
        rupx_tagged_hash("RUPX/node", pair, 64, r);
        fn >>= 1;
        sn >>= 1;
    }
    return sn == 0 && memcmp(r, root, 32) == 0;
}

static void txid_leaf(void *ctx, size_t i, uint8_t out[32]) {
    rupx_txid(&((const rupx_block *)ctx)->txs[i], out);
}

/* wtxid leaves with the coinbase's own wtxid replaced by zeros (§4.3 step 5). */
static void wtxid_leaf(void *ctx, size_t i, uint8_t out[32]) {
    if (i == 0)
        memset(out, 0, 32);
    else
        rupx_wtxid(&((const rupx_block *)ctx)->txs[i], out);
}

/* Length of the transaction starting at r without accepting it: walks §2.1 like _tx_end. */
static int tx_extent(const uint8_t *buf, size_t len, size_t start, size_t *end) {
    rupx_reader r;
    uint64_t v, n_in, n_out, i, k, n;
    const uint8_t *p;
    size_t pl;
    uint8_t type;
    int err;
    rupx_reader_init(&r, buf, len);
    r.pos = start;
    if ((err = rupx_read_varint(&r, &v)) || (err = rupx_read_varint(&r, &n_in))) return err;
    if (n_in == 0) return RUPX_ERR_NO_INPUTS;
    if (n_in > RUPX_MAX_TX_IO) return RUPX_ERR_TOO_MANY;
    for (i = 0; i < n_in; i++) {
        if (rupx_reader_remaining(&r) < 32) return RUPX_ERR_TRUNCATED;
        r.pos += 32;
        if ((err = rupx_read_varint(&r, &v)) || (err = rupx_read_varint(&r, &v))) return err;
    }
    if ((err = rupx_read_varint(&r, &n_out))) return err;
    if (n_out == 0) return RUPX_ERR_NO_OUTPUTS;
    if (n_out > RUPX_MAX_TX_IO) return RUPX_ERR_TOO_MANY;
    for (i = 0; i < n_out; i++) {
        if ((err = rupx_read_varint(&r, &v)) || (err = rupx_read_u8(&r, &type))) return err;
        if (type == RUPX_PAY_KEY || type == RUPX_PAY_SCRIPT || type == RUPX_PAY_PQ) {
            if (rupx_reader_remaining(&r) < 32) return RUPX_ERR_TRUNCATED;
            r.pos += 32;
        } else if (type == RUPX_NULL_DATA) {
            if ((err = rupx_read_bytes(&r, RUPX_MAX_NULL_DATA, &p, &pl))) return err;
        } else {
            return RUPX_ERR_OUTPUT_TYPE;
        }
    }
    if ((err = rupx_read_varint(&r, &v))) return err;
    for (i = 0; i < n_in; i++) {
        if ((err = rupx_read_varint(&r, &n))) return err;
        if (n > RUPX_MAX_WITNESS_ITEMS) return RUPX_ERR_TOO_MANY;
        for (k = 0; k < n; k++)
            if ((err = rupx_read_bytes(&r, RUPX_MAX_WITNESS_ITEM, &p, &pl))) return err;
    }
    *end = r.pos;
    return RUPX_OK;
}

int rupx_block_parse(rupx_block *b, const uint8_t *buf, size_t len, rupx_tx *txs, size_t tx_cap,
                     rupx_txin *in_pool, size_t in_cap, rupx_txout *out_pool, size_t out_cap) {
    rupx_reader r;
    uint64_t n_tx, i;
    size_t in_used = 0, out_used = 0, j, commits = 0;
    uint8_t root[32];
    const rupx_txout *commit = NULL;
    int err;

    memset(b, 0, sizeof *b);
    if (len > RUPX_MAX_BLOCK_SIZE) return RUPX_ERR_BLOCK_TOO_LARGE;
    rupx_reader_init(&r, buf, len);
    if ((err = rupx_header_read(&r, &b->header))) return err;
    if (b->header.pow_type > 1) return RUPX_ERR_POW_TYPE;
    if (b->header.pow_type == 1 && (err = rupx_read_bytes(&r, RUPX_BLOCK_AUXPOW_MAX, &b->auxpow, &b->auxpow_len)))
        return err; /* checked in context (§5.5): here it only has to be well formed */
    if ((err = rupx_read_varint(&r, &n_tx))) return err;
    if (n_tx == 0) return RUPX_ERR_NO_TXS;
    if (n_tx > tx_cap) return RUPX_ERR_CAPACITY;

    for (i = 0; i < n_tx; i++) {
        size_t end;
        if ((err = tx_extent(buf, len, r.pos, &end))) return err;
        if ((err = rupx_tx_parse(&txs[i], buf + r.pos, end - r.pos, in_pool + in_used,
                                 in_cap - in_used, out_pool + out_used, out_cap - out_used)))
            return err;
        in_used += txs[i].n_in;
        out_used += txs[i].n_out;
        r.pos = end;
    }
    if (rupx_reader_remaining(&r)) return RUPX_ERR_TRAILING_DATA;
    b->txs = txs;
    b->n_tx = (size_t)n_tx;
    b->raw = buf;
    b->len = len;

    if (!txs[0].is_coinbase) return RUPX_ERR_BAD_COINBASE;
    for (j = 1; j < b->n_tx; j++)
        if (txs[j].is_coinbase) return RUPX_ERR_BAD_COINBASE;

    rupx_merkle_root(txid_leaf, b, b->n_tx, root);
    if (memcmp(root, b->header.merkle_root, 32) != 0) return RUPX_ERR_BAD_MERKLE;

    for (j = 0; j < txs[0].n_out; j++) {
        const rupx_txout *o = &txs[0].out[j];
        if (o->type == RUPX_NULL_DATA && o->payload_len == 36 && memcmp(o->payload, witness_tag, 4) == 0) {
            commit = o;
            commits++;
        }
    }
    if (commits != 1) return RUPX_ERR_BAD_WITNESS_COMMITMENT;
    rupx_merkle_root(wtxid_leaf, b, b->n_tx, root);
    if (memcmp(root, commit->payload + 4, 32) != 0) return RUPX_ERR_BAD_WITNESS_COMMITMENT;
    (void)zero32;
    return RUPX_OK;
}
