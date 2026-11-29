#include "genesis.h"

#include <string.h>

#include "rupx/block.h"
#include "rupx/consensus.h"
#include "rupx/error.h"

uint32_t rupx_net_pow_limit(rupx_net net) {
    return net == RUPX_NET_REGTEST ? RUPX_POW_LIMIT_REGTEST
         : net == RUPX_NET_TESTNET ? RUPX_POW_LIMIT_TESTNET : RUPX_POW_LIMIT_MAINNET;
}

int rupx_genesis_build_custom(const uint8_t *commitment, size_t commitment_len, uint64_t timestamp, uint32_t pow_limit,
                              uint8_t *buf, size_t cap, size_t *len) {
    static const uint8_t zero32[32];
    rupx_header_fields hf;
    rupx_txout headline;
    if (commitment_len > RUPX_MAX_NULL_DATA) return RUPX_ERR_TOO_LONG;
    headline.amount = 0; /* the only coinbase output besides the witness commitment: unspendable */
    headline.type = RUPX_NULL_DATA;
    headline.payload = commitment;
    headline.payload_len = commitment_len;
    hf.version = 1;
    hf.prev_hash = zero32;
    hf.timestamp = timestamp;
    hf.target = pow_limit;
    hf.nonce = 0;
    return rupx_block_assemble(&hf, 0, &headline, 1, NULL, NULL, 0, buf, cap, len);
}

int rupx_genesis_build(rupx_net net, uint8_t *buf, size_t cap, size_t *len) {
    static const char *const headline[3] = {NULL, "Rupaya testnet genesis: for the people, by the people",
                                            "Rupaya regtest genesis"};
    static const uint64_t times[3] = {0, 1796083200u /* 2026-12-01 */, 1764374400u /* 2025-11-29 */};
    if (net == RUPX_NET_MAINNET) return RUPX_ERR_BAD_CONFIG; /* created on launch day (T134) */
    return rupx_genesis_build_custom((const uint8_t *)headline[net], strlen(headline[net]), times[net],
                                     rupx_net_pow_limit(net), buf, cap, len);
}
