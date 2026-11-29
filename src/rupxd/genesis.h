/* Per-network genesis blocks. Regtest and testnet genesis are fixed here. The mainnet genesis
 * does not exist until launch day (task T134: it must commit to a launch-day headline), so
 * rupx_genesis_build returns RUPX_ERR_BAD_CONFIG for mainnet. */
#ifndef RUPXD_GENESIS_H
#define RUPXD_GENESIS_H

#include <stddef.h>
#include <stdint.h>

#include "rupx/envelope.h"

uint32_t rupx_net_pow_limit(rupx_net net);
int rupx_genesis_build(rupx_net net, uint8_t *buf, size_t cap, size_t *len);
/* A genesis block whose only spendable-looking output is a NULL_DATA commitment (≤ 80 bytes). */
int rupx_genesis_build_custom(const uint8_t *commitment, size_t commitment_len, uint64_t timestamp, uint32_t pow_limit,
                              uint8_t *buf, size_t cap, size_t *len);

#endif
