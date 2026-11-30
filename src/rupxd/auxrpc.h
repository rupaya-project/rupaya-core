/* Merge mining for pools (T124, SPEC.md §5.5): hand out a block template's hash to commit to in a
 * Monero coinbase, then turn the pool's solved Monero block into a merge-mined RUPX block. The
 * fields match P2Pool's merge_mining_get_aux_block / merge_mining_submit_solution. */
#ifndef RUPXD_AUXRPC_H
#define RUPXD_AUXRPC_H

#include <stddef.h>
#include <stdint.h>

#include "node.h"

/* A new template paying `payout`; aux_hash is what the Monero coinbase must commit to. */
int rupx_aux_create(rupx_node *n, const uint8_t payout[32], uint8_t aux_hash[32], uint32_t *target,
                    uint32_t *height);
/* Complete the template with that hash from a solved Monero block and submit it to the chain. */
int rupx_aux_submit(rupx_node *n, const uint8_t aux_hash[32], const uint8_t *monero_block, size_t len,
                    const uint8_t (*aux_path)[32], size_t m, const uint8_t seed[32]);
void rupx_aux_free(rupx_node *n);

#endif
