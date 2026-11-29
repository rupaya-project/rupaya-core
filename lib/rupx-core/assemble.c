/* Coinbase rules (§4.4 steps 4 and 6) and block assembly shared by genesis, miners and tests. */
#include <stdlib.h>
#include <string.h>

#include "rupx/block.h"
#include "rupx/consensus.h"
#include "rupx/error.h"

int rupx_block_check_coinbase_height(const rupx_block *b, uint32_t height) {
    return b->txs[0].in[0].prev_index == height ? RUPX_OK : RUPX_ERR_BAD_COINBASE;
}

int rupx_block_check_coinbase_amount(const rupx_block *b, uint32_t height, uint64_t fees) {
    uint64_t total = 0;
    size_t k;
    if (fees > RUPX_MAX_SUPPLY) return RUPX_ERR_BAD_COINBASE_AMOUNT;
    for (k = 0; k < b->txs[0].n_out; k++) {
        total += b->txs[0].out[k].amount; /* each ≤ 10^16 (§2.1), so the bound check below catches overflow */
        if (total > RUPX_MAX_SUPPLY) return RUPX_ERR_BAD_COINBASE_AMOUNT;
    }
    return total <= rupx_subsidy(height) + fees ? RUPX_OK : RUPX_ERR_BAD_COINBASE_AMOUNT;
}

typedef struct {
    const uint8_t (*ids)[32];
} leaves;

static void leaf(void *p, size_t i, uint8_t out[32]) {
    memcpy(out, ((leaves *)p)->ids[i], 32);
}

int rupx_block_assemble(const rupx_header_fields *hf, uint32_t height, const rupx_txout *cb_outs, size_t n_cb_outs,
                        const uint8_t *const *txs, const size_t *tx_lens, size_t n, uint8_t *out, size_t cap,
                        size_t *len) {
    static rupx_txin in[RUPX_MAX_TX_IO];
    static rupx_txout outs[RUPX_MAX_TX_IO];
    uint8_t (*ids)[32] = malloc((n + 1) * 32), commit[36], zero32[32] = {0}, root[32], cb[4096];
    rupx_writer w;
    rupx_tx tx;
    leaves lv;
    size_t i, cb_len;
    int err = RUPX_OK;
    if (!ids) return RUPX_ERR_IO;
    lv.ids = (const uint8_t(*)[32])ids;

    memset(ids[0], 0, 32); /* the coinbase cannot commit to its own wtxid */
    for (i = 0; i < n; i++) {
        if ((err = rupx_tx_parse(&tx, txs[i], tx_lens[i], in, RUPX_MAX_TX_IO, outs, RUPX_MAX_TX_IO))) goto done;
        rupx_wtxid(&tx, ids[i + 1]);
    }
    memcpy(commit, "RPXW", 4);
    rupx_merkle_root(leaf, &lv, n + 1, commit + 4);

    rupx_writer_init(&w, cb, sizeof cb);
    rupx_write_varint(&w, 1);
    rupx_write_varint(&w, 1);
    rupx_write_raw(&w, zero32, 32);
    rupx_write_varint(&w, height);
    rupx_write_varint(&w, 0);
    rupx_write_varint(&w, n_cb_outs + 1);
    for (i = 0; i < n_cb_outs; i++) rupx_write_txout(&w, &cb_outs[i]);
    rupx_write_varint(&w, 0);
    rupx_write_u8(&w, RUPX_NULL_DATA);
    rupx_write_bytes(&w, commit, sizeof commit);
    rupx_write_varint(&w, 0); /* locktime */
    rupx_write_varint(&w, 0); /* coinbase witness: no items */
    if (w.err) { err = RUPX_ERR_BUFFER_FULL; goto done; }
    cb_len = w.len;
    if ((err = rupx_tx_parse(&tx, cb, cb_len, in, RUPX_MAX_TX_IO, outs, RUPX_MAX_TX_IO))) goto done;
    rupx_txid(&tx, ids[0]);
    for (i = 0; i < n; i++) {
        rupx_tx_parse(&tx, txs[i], tx_lens[i], in, RUPX_MAX_TX_IO, outs, RUPX_MAX_TX_IO);
        rupx_txid(&tx, ids[i + 1]);
    }
    rupx_merkle_root(leaf, &lv, n + 1, root);

    rupx_writer_init(&w, out, cap);
    rupx_write_u32(&w, hf->version);
    rupx_write_raw(&w, hf->prev_hash, 32);
    rupx_write_raw(&w, root, 32);
    rupx_write_u64(&w, hf->timestamp);
    rupx_write_u32(&w, hf->target);
    rupx_write_u64(&w, hf->nonce);
    rupx_write_u8(&w, 0);
    rupx_write_varint(&w, n + 1);
    rupx_write_raw(&w, cb, cb_len);
    for (i = 0; i < n; i++) rupx_write_raw(&w, txs[i], tx_lens[i]);
    if (w.err || w.len > RUPX_MAX_BLOCK_SIZE) { err = RUPX_ERR_BLOCK_TOO_LARGE; goto done; }
    *len = w.len;
done:
    free(ids);
    return err;
}
