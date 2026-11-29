#include "genesis.h"

#include <string.h>

#include "rupx/block.h"
#include "rupx/consensus.h"
#include "rupx/encoding.h"
#include "rupx/error.h"
#include "rupx/hash.h"

uint32_t rupx_net_pow_limit(rupx_net net) {
    return net == RUPX_NET_REGTEST ? RUPX_POW_LIMIT_REGTEST
         : net == RUPX_NET_TESTNET ? RUPX_POW_LIMIT_TESTNET : RUPX_POW_LIMIT_MAINNET;
}

static void zero_leaf(void *ctx, size_t i, uint8_t out[32]) {
    (void)ctx; (void)i;
    memset(out, 0, 32);
}

static void txid_leaf(void *ctx, size_t i, uint8_t out[32]) {
    (void)i;
    memcpy(out, ctx, 32);
}

int rupx_genesis_build(rupx_net net, uint8_t *buf, size_t cap, size_t *len) {
    static const char *const headline[3] = {NULL, "Rupaya testnet genesis: for the people, by the people",
                                            "Rupaya regtest genesis"};
    static const uint64_t times[3] = {0, 1796083200u /* 2026-12-01 */, 1764374400u /* 2025-11-29 */};
    uint8_t cb[256], commit[36], txid[32], root[32], zero32[32] = {0};
    rupx_writer w;
    rupx_txin in;
    rupx_txout out[2];
    rupx_tx tx;
    size_t cb_len;
    if (net == RUPX_NET_MAINNET) return RUPX_ERR_BAD_CONFIG;

    /* Coinbase: height 0, two unspendable NULL_DATA outputs (headline, witness commitment). */
    memcpy(commit, "RPXW", 4);
    rupx_merkle_root(zero_leaf, NULL, 1, commit + 4);
    rupx_writer_init(&w, cb, sizeof cb);
    rupx_write_varint(&w, 1);                 /* version */
    rupx_write_varint(&w, 1);                 /* n_in */
    rupx_write_raw(&w, zero32, 32);
    rupx_write_varint(&w, 0);                 /* prev_index = height 0 */
    rupx_write_varint(&w, 0);                 /* sequence */
    rupx_write_varint(&w, 2);                 /* n_out */
    rupx_write_varint(&w, 0);
    rupx_write_u8(&w, RUPX_NULL_DATA);
    rupx_write_bytes(&w, (const uint8_t *)headline[net], strlen(headline[net]));
    rupx_write_varint(&w, 0);
    rupx_write_u8(&w, RUPX_NULL_DATA);
    rupx_write_bytes(&w, commit, sizeof commit);
    rupx_write_varint(&w, 0);                 /* locktime */
    rupx_write_varint(&w, 0);                 /* witness: no items */
    if (w.err) return RUPX_ERR_BUFFER_FULL;
    cb_len = w.len;
    if (rupx_tx_parse(&tx, cb, cb_len, &in, 1, out, 2) != RUPX_OK) return RUPX_ERR_COINBASE_FORM;
    rupx_txid(&tx, txid);
    rupx_merkle_root(txid_leaf, txid, 1, root);

    rupx_writer_init(&w, buf, cap);
    rupx_write_u32(&w, 1);
    rupx_write_raw(&w, zero32, 32);
    rupx_write_raw(&w, root, 32);
    rupx_write_u64(&w, times[net]);
    rupx_write_u32(&w, rupx_net_pow_limit(net));
    rupx_write_u64(&w, 0);
    rupx_write_u8(&w, 0);
    rupx_write_varint(&w, 1);
    rupx_write_raw(&w, cb, cb_len);
    if (w.err) return RUPX_ERR_BUFFER_FULL;
    *len = w.len;
    return RUPX_OK;
}
