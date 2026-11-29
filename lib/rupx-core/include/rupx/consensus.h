/* SPEC.md §5: issuance, compact targets, work, LWMA-1, median-time-past, RandomX seed heights. */
#ifndef RUPX_CONSENSUS_H
#define RUPX_CONSENSUS_H

#include <stddef.h>
#include <stdint.h>

#include "rupx/u256.h"

#define RUPX_MINT_BLOCKS 525600u
#define RUPX_SUBSIDY 19025875190ULL
#define RUPX_SUBSIDY_REMAINDER 136000ULL
#define RUPX_POW_LIMIT_MAINNET 0x1f00ffffu
#define RUPX_POW_LIMIT_TESTNET 0x1f00ffffu
#define RUPX_POW_LIMIT_REGTEST 0x207fffffu
#define RUPX_TARGET_SPACING 120
#define RUPX_LWMA_N 72
#define RUPX_FUTURE_TIME_LIMIT 360
#define RUPX_MTP_WINDOW 11

/* §5.1 */
uint64_t rupx_subsidy(uint64_t height);

/* §5.2: RUPX_OK or RUPX_ERR_BAD_TARGET. */
int rupx_compact_decode(uint32_t compact, rupx_u256 *target);
uint32_t rupx_compact_encode(const rupx_u256 *target);

/* §5.6: work = floor(2^256 / (target + 1)). */
void rupx_work(const rupx_u256 *target, rupx_u256 *work);

/* §5.3: timestamps[h], targets[h] for heights 0 … n−1; returns the compact target for height n. */
uint32_t rupx_lwma_next(const uint64_t *timestamps, const uint32_t *targets, size_t n,
                        uint32_t pow_limit);

/* §5.3 median-time-past at height h over timestamps[0 … h]. */
uint64_t rupx_mtp(const uint64_t *timestamps, uint32_t h);

/* §5.4: the height whose block hash keys RandomX for a block at height h. */
uint32_t rupx_seed_height(uint32_t h);

#endif
