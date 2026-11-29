/* SPEC.md §5.4: RandomX proof of work (node/host only — never built for microcontrollers).
 * Uses RandomX light mode (256 MiB cache, re-initialised only when the key changes).
 * Not thread-safe: one caller at a time. */
#ifndef RUPX_POW_H
#define RUPX_POW_H

#include <stddef.h>
#include <stdint.h>

#include "rupx/u256.h"

/* 32-byte RandomX hash of input under key. Returns 0, or −1 if RandomX could not allocate. */
int rupx_pow_hash(const uint8_t *key, size_t key_len, const uint8_t *input, size_t input_len,
                  uint8_t out[32]);

/* 1 if the hash, read as a little-endian 256-bit integer, is ≤ target. */
int rupx_pow_meets_target(const uint8_t hash[32], const rupx_u256 *target);

/* Free the cached RandomX state. */
void rupx_pow_release(void);

/* Multi-threaded mining state for one key: a shared cache (and, in fast mode, the 2 GiB dataset
 * built with all threads) plus one VM per thread. Falls back to light mode if fast mode cannot
 * allocate. NULL if even light mode fails. */
typedef struct rupx_pow_miner rupx_pow_miner;
rupx_pow_miner *rupx_pow_miner_create(const uint8_t *key, size_t key_len, unsigned threads, int want_fast);
int rupx_pow_miner_is_fast(const rupx_pow_miner *m);
unsigned rupx_pow_miner_threads(const rupx_pow_miner *m);
/* Thread-safe for distinct `thread` indices. */
void rupx_pow_miner_hash(rupx_pow_miner *m, unsigned thread, const uint8_t *input, size_t len, uint8_t out[32]);
void rupx_pow_miner_free(rupx_pow_miner *m);

/* Grind nonces (header bytes 80..88) over all miner threads until the 88-byte header core
 * meets target, *stop becomes non-zero, or max_tries pass in total. Returns 1 if found. */
int rupx_pow_grind(rupx_pow_miner *m, uint8_t header_core[88], const rupx_u256 *target, uint64_t max_tries,
                   volatile int *stop);

#endif
