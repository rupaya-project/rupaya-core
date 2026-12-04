/* SPEC.md §2.1–§2.3. Checks run in the order SPEC.md lists them so error names match vectors. */
#include "rupx/tx.h"

#include <string.h>

#include "rupx/error.h"
#include "rupx/hash.h"

static const uint8_t zero32[32];

int rupx_read_txout(rupx_reader *r, rupx_txout *out) {
    uint64_t amount;
    uint8_t type;
    int err;
    if ((err = rupx_read_varint(r, &amount))) return err;
    if (amount > RUPX_MAX_SUPPLY) return r->err = RUPX_ERR_AMOUNT_RANGE;
    if ((err = rupx_read_u8(r, &type))) return err;
    out->amount = amount;
    out->type = type;
    switch (type) {
    case RUPX_PAY_KEY:
    case RUPX_PAY_SCRIPT:
    case RUPX_PAY_PQ:
        if (rupx_reader_remaining(r) < 32) return r->err = RUPX_ERR_TRUNCATED;
        out->payload = r->data + r->pos;
        out->payload_len = 32;
        r->pos += 32;
        return RUPX_OK;
    case RUPX_NULL_DATA:
        if ((err = rupx_read_bytes(r, RUPX_MAX_NULL_DATA, &out->payload, &out->payload_len)))
            return err;
        if (amount != 0) return r->err = RUPX_ERR_NULL_DATA_AMOUNT;
        return RUPX_OK;
    default:
        return r->err = RUPX_ERR_OUTPUT_TYPE;
    }
}

int rupx_write_txout(rupx_writer *w, const rupx_txout *out) {
    rupx_write_varint(w, out->amount);
    rupx_write_u8(w, out->type);
    if (out->type == RUPX_NULL_DATA) return rupx_write_bytes(w, out->payload, out->payload_len);
    return rupx_write_raw(w, out->payload, out->payload_len);
}

static int read_u32_varint(rupx_reader *r, uint32_t *out) {
    uint64_t v;
    int err = rupx_read_varint(r, &v);
    if (err) return err;
    if (v > 0xFFFFFFFFu) return r->err = RUPX_ERR_RANGE;
    *out = (uint32_t)v;
    return RUPX_OK;
}

/* Reads n_in or n_out: 1..RUPX_MAX_TX_IO, and must fit the caller's array. */
static int read_count(rupx_reader *r, int empty_err, size_t cap, size_t *out) {
    uint64_t n;
    int err = rupx_read_varint(r, &n);
    if (err) return err;
    if (n == 0) return r->err = empty_err;
    if (n > RUPX_MAX_TX_IO) return r->err = RUPX_ERR_TOO_MANY;
    if (n > cap) return r->err = RUPX_ERR_CAPACITY;
    *out = (size_t)n;
    return RUPX_OK;
}

int rupx_tx_parse(rupx_tx *tx, const uint8_t *buf, size_t len, rupx_txin *in, size_t in_cap,
                  rupx_txout *out, size_t out_cap) {
    rupx_reader r;
    size_t i;
    int err;

    memset(tx, 0, sizeof *tx);
    if (len > RUPX_MAX_TX_SIZE) return RUPX_ERR_TX_TOO_LARGE;
    rupx_reader_init(&r, buf, len);

    if ((err = rupx_read_varint(&r, &tx->version))) return err;
    if ((err = read_count(&r, RUPX_ERR_NO_INPUTS, in_cap, &tx->n_in))) return err;
    for (i = 0; i < tx->n_in; i++) {
        if (rupx_reader_remaining(&r) < 32) return RUPX_ERR_TRUNCATED;
        in[i].prev_txid = buf + r.pos;
        r.pos += 32;
        if ((err = read_u32_varint(&r, &in[i].prev_index))) return err;
        if ((err = read_u32_varint(&r, &in[i].sequence))) return err;
    }
    if ((err = read_count(&r, RUPX_ERR_NO_OUTPUTS, out_cap, &tx->n_out))) return err;
    for (i = 0; i < tx->n_out; i++)
        if ((err = rupx_read_txout(&r, &out[i]))) return err;
    if ((err = rupx_read_varint(&r, &tx->locktime))) return err;
    tx->base_len = r.pos;

    for (i = 0; i < tx->n_in; i++) {
        uint64_t n_items, k;
        size_t start = r.pos;
        if ((err = rupx_read_varint(&r, &n_items))) return err;
        if (n_items > RUPX_MAX_WITNESS_ITEMS) return RUPX_ERR_TOO_MANY;
        for (k = 0; k < n_items; k++) {
            const uint8_t *item;
            size_t item_len;
            if ((err = rupx_read_bytes(&r, RUPX_MAX_WITNESS_ITEM, &item, &item_len))) return err;
        }
        in[i].witness = buf + start;
        in[i].witness_len = r.pos - start;
        in[i].n_items = (uint32_t)n_items;
    }
    if (rupx_reader_remaining(&r) != 0) return RUPX_ERR_TRAILING_DATA;

    /* §2.2 coinbase form */
    if (memcmp(in[0].prev_txid, zero32, 32) == 0) {
        if (tx->n_in != 1 || in[0].sequence != 0 || in[0].n_items > 1) return RUPX_ERR_COINBASE_FORM;
        if (in[0].n_items == 1) {
            const uint8_t *item;
            size_t item_len;
            tx->in = in; /* needed by rupx_tx_witness_item */
            tx->n_in = 1;
            rupx_tx_witness_item(tx, 0, 0, &item, &item_len);
            if (item_len > RUPX_MAX_COINBASE_EXTRA) return RUPX_ERR_COINBASE_FORM;
        }
        tx->is_coinbase = 1;
    } else {
        for (i = 1; i < tx->n_in; i++)
            if (memcmp(in[i].prev_txid, zero32, 32) == 0) return RUPX_ERR_COINBASE_FORM;
    }

    tx->in = in;
    tx->out = out;
    tx->raw = buf;
    tx->len = len;
    return RUPX_OK;
}

int rupx_tx_witness_item(const rupx_tx *tx, size_t i, uint32_t k, const uint8_t **item,
                         size_t *item_len) {
    rupx_reader r;
    uint64_t n;
    uint32_t j;
    int err;
    if (i >= tx->n_in || k >= tx->in[i].n_items) return RUPX_ERR_RANGE;
    rupx_reader_init(&r, tx->in[i].witness, tx->in[i].witness_len);
    if ((err = rupx_read_varint(&r, &n))) return err;
    for (j = 0; j <= k; j++)
        if ((err = rupx_read_bytes(&r, RUPX_MAX_WITNESS_ITEM, item, item_len))) return err;
    return RUPX_OK;
}

void rupx_txid(const rupx_tx *tx, uint8_t out[32]) {
    rupx_tagged_hash("RUPX/tx", tx->raw, tx->base_len, out);
}

void rupx_wtxid(const rupx_tx *tx, uint8_t out[32]) {
    rupx_tagged_hash("RUPX/wtx", tx->raw, tx->len, out);
}

void rupx_script_hash(const uint8_t *script, size_t len, uint8_t out[32]) {
    rupx_tagged_hash("RUPX/script", script, len, out);
}
