/* Minimal unsigned 256-bit integers for targets and chain work (SPEC.md §5.2, §5.3, §5.6). */
#ifndef RUPX_U256_H
#define RUPX_U256_H

#include <stdint.h>

typedef struct {
    uint32_t w[8]; /* little-endian words: w[0] is least significant */
} rupx_u256;

void rupx_u256_zero(rupx_u256 *a);
void rupx_u256_from_u64(rupx_u256 *a, uint64_t v);
void rupx_u256_from_le(rupx_u256 *a, const uint8_t in[32]);
void rupx_u256_to_le(const rupx_u256 *a, uint8_t out[32]);
int rupx_u256_cmp(const rupx_u256 *a, const rupx_u256 *b); /* −1, 0, 1 */
int rupx_u256_is_zero(const rupx_u256 *a);
int rupx_u256_bits(const rupx_u256 *a);                     /* bit length, 0 for zero */
/* r = a + b; returns 1 on overflow (r wraps). r may alias a or b. */
int rupx_u256_add(rupx_u256 *r, const rupx_u256 *a, const rupx_u256 *b);
/* r = a · m; returns 1 on overflow. */
int rupx_u256_mul_u64(rupx_u256 *r, const rupx_u256 *a, uint64_t m);
/* q = a / d (d ≠ 0, integer division). */
void rupx_u256_div(rupx_u256 *q, const rupx_u256 *a, const rupx_u256 *d);
void rupx_u256_div_u64(rupx_u256 *q, const rupx_u256 *a, uint64_t d);
void rupx_u256_shl(rupx_u256 *r, const rupx_u256 *a, unsigned n);
void rupx_u256_shr(rupx_u256 *r, const rupx_u256 *a, unsigned n);

#endif
