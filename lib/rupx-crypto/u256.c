/* Unsigned 256-bit arithmetic on eight little-endian 32-bit words. Constant-size, no heap. */
#include "rupx/u256.h"

#include <string.h>

void rupx_u256_zero(rupx_u256 *a) {
    memset(a, 0, sizeof *a);
}

void rupx_u256_from_u64(rupx_u256 *a, uint64_t v) {
    rupx_u256_zero(a);
    a->w[0] = (uint32_t)v;
    a->w[1] = (uint32_t)(v >> 32);
}

void rupx_u256_from_le(rupx_u256 *a, const uint8_t in[32]) {
    int i;
    for (i = 0; i < 8; i++)
        a->w[i] = (uint32_t)in[4 * i] | (uint32_t)in[4 * i + 1] << 8 | (uint32_t)in[4 * i + 2] << 16 |
                  (uint32_t)in[4 * i + 3] << 24;
}

void rupx_u256_to_le(const rupx_u256 *a, uint8_t out[32]) {
    int i;
    for (i = 0; i < 8; i++) {
        out[4 * i] = (uint8_t)a->w[i];
        out[4 * i + 1] = (uint8_t)(a->w[i] >> 8);
        out[4 * i + 2] = (uint8_t)(a->w[i] >> 16);
        out[4 * i + 3] = (uint8_t)(a->w[i] >> 24);
    }
}

int rupx_u256_cmp(const rupx_u256 *a, const rupx_u256 *b) {
    int i;
    for (i = 7; i >= 0; i--)
        if (a->w[i] != b->w[i]) return a->w[i] < b->w[i] ? -1 : 1;
    return 0;
}

int rupx_u256_is_zero(const rupx_u256 *a) {
    int i;
    for (i = 0; i < 8; i++)
        if (a->w[i]) return 0;
    return 1;
}

int rupx_u256_bits(const rupx_u256 *a) {
    int i, b;
    for (i = 7; i >= 0; i--)
        if (a->w[i]) {
            for (b = 31; b >= 0; b--)
                if (a->w[i] >> b & 1) return i * 32 + b + 1;
        }
    return 0;
}

int rupx_u256_add(rupx_u256 *r, const rupx_u256 *a, const rupx_u256 *b) {
    uint64_t carry = 0;
    int i;
    for (i = 0; i < 8; i++) {
        uint64_t s = (uint64_t)a->w[i] + b->w[i] + carry;
        r->w[i] = (uint32_t)s;
        carry = s >> 32;
    }
    return (int)carry;
}

int rupx_u256_mul_u64(rupx_u256 *r, const rupx_u256 *a, uint64_t m) {
    /* Multiply by the two 32-bit halves of m and add; any bits beyond 256 mean overflow. */
    uint32_t lo = (uint32_t)m, hi = (uint32_t)(m >> 32);
    uint32_t acc[10];
    uint64_t carry;
    int i, overflow = 0;
    memset(acc, 0, sizeof acc);
    for (carry = 0, i = 0; i < 8; i++) {
        uint64_t p = (uint64_t)a->w[i] * lo + acc[i] + carry;
        acc[i] = (uint32_t)p;
        carry = p >> 32;
    }
    acc[8] = (uint32_t)carry;
    for (carry = 0, i = 0; i < 8; i++) {
        uint64_t p = (uint64_t)a->w[i] * hi + acc[i + 1] + carry;
        acc[i + 1] = (uint32_t)p;
        carry = p >> 32;
    }
    acc[9] = (uint32_t)carry;
    if (acc[8] || acc[9]) overflow = 1;
    memcpy(r->w, acc, sizeof r->w);
    return overflow;
}

void rupx_u256_shl(rupx_u256 *r, const rupx_u256 *a, unsigned n) {
    rupx_u256 t;
    unsigned words = n / 32, bits = n % 32;
    int i;
    rupx_u256_zero(&t);
    for (i = 7; i >= (int)words; i--) {
        t.w[i] = a->w[i - words] << bits;
        if (bits && i - (int)words - 1 >= 0) t.w[i] |= a->w[i - words - 1] >> (32 - bits);
    }
    *r = t;
}

void rupx_u256_shr(rupx_u256 *r, const rupx_u256 *a, unsigned n) {
    rupx_u256 t;
    unsigned words = n / 32, bits = n % 32;
    int i;
    rupx_u256_zero(&t);
    for (i = 0; i + (int)words < 8; i++) {
        t.w[i] = a->w[i + words] >> bits;
        if (bits && i + (int)words + 1 < 8) t.w[i] |= a->w[i + words + 1] << (32 - bits);
    }
    *r = t;
}

static void sub_in_place(rupx_u256 *a, const rupx_u256 *b) {
    int64_t borrow = 0;
    int i;
    for (i = 0; i < 8; i++) {
        int64_t d = (int64_t)a->w[i] - b->w[i] - borrow;
        borrow = d < 0;
        a->w[i] = (uint32_t)(d + (borrow ? ((int64_t)1 << 32) : 0));
    }
}

void rupx_u256_div(rupx_u256 *q, const rupx_u256 *a, const rupx_u256 *d) {
    /* Binary long division: at most 256 shift-and-subtract steps. */
    rupx_u256 rem, num = *a, div = *d, quot;
    int shift = rupx_u256_bits(&num) - rupx_u256_bits(&div);
    rupx_u256_zero(&quot);
    if (shift < 0) {
        *q = quot;
        return;
    }
    rupx_u256_shl(&div, &div, (unsigned)shift);
    rem = num;
    for (; shift >= 0; shift--) {
        if (rupx_u256_cmp(&rem, &div) >= 0) {
            sub_in_place(&rem, &div);
            quot.w[shift / 32] |= (uint32_t)1 << (shift % 32);
        }
        rupx_u256_shr(&div, &div, 1);
    }
    *q = quot;
}

void rupx_u256_div_u64(rupx_u256 *q, const rupx_u256 *a, uint64_t d) {
    rupx_u256 dd;
    if (d && d <= 0xffffffffu) { /* one word at a time: LWMA's divisor, once per header in sync */
        uint64_t rem = 0;
        int i;
        for (i = 7; i >= 0; i--) {
            uint64_t cur = rem << 32 | a->w[i];
            q->w[i] = (uint32_t)(cur / d);
            rem = cur % d;
        }
        return;
    }
    rupx_u256_from_u64(&dd, d);
    rupx_u256_div(q, a, &dd);
}
