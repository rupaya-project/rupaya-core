/* Block templates and nonce grinding (regtest/testnet mining, RPC getblocktemplate, tests). */
#ifndef RUPXD_MINER_H
#define RUPXD_MINER_H

#include <stddef.h>
#include <stdint.h>

#include "chainstate.h"

/* Build a block on the current tip paying subsidy + fees to payout (x-only key) and including
 * txs[0 … n) in order (each already valid against the tip, parents before children). */
int rupx_template_build(rupx_chainstate *cs, const uint8_t payout[32], const uint8_t *const *txs,
                        const size_t *tx_lens, size_t n, uint64_t fees, uint8_t *out, size_t cap,
                        size_t *len);

/* Try nonces until the header meets its target (RUPX_OK) or max_tries pass (RUPX_ERR_BAD_POW). */
int rupx_template_grind(const uint8_t seed_key[32], uint8_t *block, uint64_t max_tries);

#endif
