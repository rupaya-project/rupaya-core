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

#endif
