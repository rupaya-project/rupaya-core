/* SPEC.md §3.4: minimal little-endian sign-magnitude numbers, at most 8 bytes. */
#include "rupx/error.h"
#include "rupx/vm.h"

int rupx_num_decode(const uint8_t *p, size_t len, int64_t *out) {
    uint64_t mag = 0;
    size_t i;
    if (len > 8) return RUPX_ERR_NUM_ENCODING;
    if (len == 0) {
        *out = 0;
        return RUPX_OK;
    }
    /* Minimal: the last byte carries value bits, unless it only holds the sign for a
     * previous byte whose high bit is set. */
    if ((p[len - 1] & 0x7f) == 0 && (len == 1 || !(p[len - 2] & 0x80))) return RUPX_ERR_NUM_ENCODING;
    for (i = len; i-- > 0;) mag = mag << 8 | p[i];
    mag &= ~((uint64_t)0x80 << (8 * (len - 1))); /* clear the sign bit; mag ≤ 2^63 − 1 */
    *out = (p[len - 1] & 0x80) ? -(int64_t)mag : (int64_t)mag;
    return RUPX_OK;
}

size_t rupx_num_encode(int64_t v, uint8_t out[9]) {
    /* Callers only pass values in −(2^63−1) … 2^63−1, so the negation cannot overflow. */
    uint64_t mag = v < 0 ? (uint64_t)(-v) : (uint64_t)v;
    size_t n = 0;
    while (mag) {
        out[n++] = (uint8_t)(mag & 0xff);
        mag >>= 8;
    }
    if (n == 0) return 0;
    if (out[n - 1] & 0x80)
        out[n++] = v < 0 ? 0x80 : 0x00;
    else if (v < 0)
        out[n - 1] |= 0x80;
    return n;
}
