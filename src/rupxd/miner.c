#include "miner.h"

#include <stdlib.h>
#include <string.h>

#include "rupx/consensus.h"
#include "rupx/error.h"
#include "rupx/pow.h"

typedef struct {
    const uint8_t (*ids)[32];
} leaves;

static void leaf(void *p, size_t i, uint8_t out[32]) {
    memcpy(out, ((leaves *)p)->ids[i], 32);
}

int rupx_template_build(rupx_chainstate *cs, const uint8_t payout[32], const uint8_t *const *txs,
                        const size_t *tx_lens, size_t n, uint64_t fees, uint8_t *out, size_t cap,
                        size_t *len) {
    rupx_node_entry *tip = rupx_cs_tip(cs);
    uint32_t height = tip->ce.height + 1;
    uint8_t (*ids)[32] = malloc((n + 1) * 32), commit[36], cb[256], zero32[32] = {0}, root[32];
    uint64_t now = cs->now(), mtp = rupx_cs_mtp(tip), ts = now > mtp ? now : mtp + 1;
    rupx_writer w;
    rupx_tx tx;
    rupx_txin in1;
    rupx_txout out2[2];
    leaves lv;
    size_t i, cb_len;
    int err = RUPX_OK;

    if (!ids) return RUPX_ERR_IO;
    lv.ids = (const uint8_t(*)[32])ids;
    /* Witness commitment: wtxids with the coinbase slot zeroed. */
    memset(ids[0], 0, 32);
    for (i = 0; i < n; i++) {
        if ((err = rupx_tx_parse(&tx, txs[i], tx_lens[i], cs->ins, RUPX_MAX_TX_IO, cs->outs, RUPX_MAX_TX_IO)))
            goto done;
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
    rupx_write_varint(&w, 2);
    rupx_write_varint(&w, rupx_subsidy(height) + fees);
    rupx_write_u8(&w, RUPX_PAY_KEY);
    rupx_write_raw(&w, payout, 32);
    rupx_write_varint(&w, 0);
    rupx_write_u8(&w, RUPX_NULL_DATA);
    rupx_write_bytes(&w, commit, sizeof commit);
    rupx_write_varint(&w, 0);
    rupx_write_varint(&w, 0);
    cb_len = w.len;
    if ((err = rupx_tx_parse(&tx, cb, cb_len, &in1, 1, out2, 2))) goto done;
    rupx_txid(&tx, ids[0]);
    for (i = 0; i < n; i++) {
        rupx_tx_parse(&tx, txs[i], tx_lens[i], cs->ins, RUPX_MAX_TX_IO, cs->outs, RUPX_MAX_TX_IO);
        rupx_txid(&tx, ids[i + 1]);
    }
    rupx_merkle_root(leaf, &lv, n + 1, root);

    rupx_writer_init(&w, out, cap);
    rupx_write_u32(&w, 1);
    rupx_write_raw(&w, tip->ce.hash, 32);
    rupx_write_raw(&w, root, 32);
    rupx_write_u64(&w, ts);
    rupx_write_u32(&w, rupx_cs_next_target(cs, tip));
    rupx_write_u64(&w, 0);
    rupx_write_u8(&w, 0);
    rupx_write_varint(&w, n + 1);
    rupx_write_raw(&w, cb, cb_len);
    for (i = 0; i < n; i++) rupx_write_raw(&w, txs[i], tx_lens[i]);
    if (w.err || w.len > RUPX_MAX_BLOCK_SIZE) {
        err = RUPX_ERR_BLOCK_TOO_LARGE;
        goto done;
    }
    *len = w.len;
done:
    free(ids);
    return err;
}

int rupx_template_grind(const uint8_t seed_key[32], uint8_t *block, uint64_t max_tries) {
    rupx_u256 target;
    uint32_t compact = (uint32_t)block[76] | (uint32_t)block[77] << 8 | (uint32_t)block[78] << 16 |
                       (uint32_t)block[79] << 24;
    uint64_t nonce;
    uint8_t hash[32];
    int i;
    if (rupx_compact_decode(compact, &target)) return RUPX_ERR_BAD_TARGET;
    for (nonce = 0; nonce < max_tries; nonce++) {
        for (i = 0; i < 8; i++) block[80 + i] = (uint8_t)(nonce >> (8 * i));
        if (rupx_pow_hash(seed_key, 32, block, RUPX_HEADER_CORE_LEN, hash)) return RUPX_ERR_IO;
        if (rupx_pow_meets_target(hash, &target)) return RUPX_OK;
    }
    return RUPX_ERR_BAD_POW;
}
