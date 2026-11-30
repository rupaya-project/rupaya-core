/* rupx_u256_div_u64's one-word fast path gives exactly what full division gives. */
#include "rupx/u256.h"
#include "rupx_test.h"

static uint64_t rng = 0x243F6A8885A308D3ULL;
static uint64_t next(void) {
    rng ^= rng << 13;
    rng ^= rng >> 7;
    rng ^= rng << 17;
    return rng;
}

RUPX_TEST(test_div_u64_matches_div) {
    int i, k;
    for (i = 0; i < 20000; i++) {
        rupx_u256 a, d, q1, q2;
        uint64_t dv;
        for (k = 0; k < 8; k++) a.w[k] = (uint32_t)next();
        if (i % 4 == 0) for (k = (int)(next() % 8); k < 8; k++) a.w[k] = 0; /* small values too */
        dv = i % 3 == 0 ? next() : (next() & 0xffffffffu) | 1; /* both paths */
        if (i % 7 == 0) dv = 22705920; /* LWMA's k * N */
        rupx_u256_div_u64(&q1, &a, dv);
        rupx_u256_from_u64(&d, dv);
        rupx_u256_div(&q2, &a, &d);
        if (rupx_u256_cmp(&q1, &q2) != 0) {
            RUPX_CHECK(0);
            return;
        }
    }
    RUPX_CHECK(1);
}

int main(void) {
    RUPX_RUN(test_div_u64_matches_div);
    return RUPX_TEST_RESULT();
}
