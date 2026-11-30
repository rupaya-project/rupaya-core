/* SPEC.md §5.5: merge-mined proof of work (Monero AuxPoW), steps 1-4. Step 5 hashes the returned
 * Monero hashing blob with RandomX under the returned seed (rupx-pow); step 6 needs the chain
 * (src/rupxd/chainstate.c). Host only: microcontrollers do not check proof of work. */
#ifndef RUPX_AUXPOW_H
#define RUPX_AUXPOW_H

#include <stddef.h>
#include <stdint.h>

#define RUPX_AUXPOW_MAX 4000
#define RUPX_AUXPOW_SEED_CAP 2112 /* §5.5 step 6: blocks a RandomX seed may serve after its first use */
#define RUPX_MONERO_BLOB_MAX (64 + 32 + 10)

/* Original Keccak-256 (padding 0x01): Monero's cn_fast_hash. */
void rupx_keccak256(const uint8_t *in, size_t len, uint8_t out[32]);

/* §5.5 Monero tree path; returns 1 and the root if path has exactly the needed length. */
int rupx_monero_root_from_path(const uint8_t leaf[32], uint64_t index, uint64_t n, const uint8_t (*path)[32],
                               size_t path_len, uint8_t root[32]);
/* The path for leaf `index` of n leaves (2 <= n <= 2^20); returns its length (0 on error or n = 1). */
size_t rupx_monero_tree_path(const uint8_t (*leaves)[32], size_t n, size_t index, uint8_t (*path)[32]);

/* Steps 1-4 for a block whose hash is aux_hash on the network whose genesis hash is chain_id.
 * On success: blob/blob_len is the Monero hashing blob, seed the RandomX key. */
int rupx_auxpow_check(const uint8_t *auxpow, size_t len, const uint8_t aux_hash[32], const uint8_t chain_id[32],
                      uint8_t blob[RUPX_MONERO_BLOB_MAX], size_t *blob_len, uint8_t seed[32]);

/* Build the §5.5 proof from a whole Monero block blob (header, miner tx, tx hash list), as a pool
 * hands it over (P2Pool's merge_mining_submit_solution "blob"), plus RUPX's aux path and the seed. */
int rupx_auxpow_from_monero_block(const uint8_t *blob, size_t len, const uint8_t (*aux_path)[32], size_t m,
                                  const uint8_t seed[32], uint8_t *out, size_t cap, size_t *out_len);

#endif
