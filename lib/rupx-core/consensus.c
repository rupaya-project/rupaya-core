/* SPEC.md §5.1–§5.4. Mirrors rupx_ref.py: subsidy, compact_decode/encode, work, lwma_next, mtp,
 * seed_height. */
#include "rupx/consensus.h"

#include "rupx/error.h"

uint64_t rupx_subsidy(uint64_t h) {
    if (h == 0 || h > RUPX_MINT_BLOCKS) return 0;
    return RUPX_SUBSIDY + (h == RUPX_MINT_BLOCKS ? RUPX_SUBSIDY_REMAINDER : 0);
}

int rupx_compact_decode(uint32_t c, rupx_u256 *t) {
    uint32_t e = c >> 24, m = c & 0x007fffff;
    rupx_u256_zero(t);
    if (c & 0x00800000) return RUPX_ERR_BAD_TARGET;
    if (e <= 3) {
        rupx_u256_from_u64(t, m >> (8 * (3 - e)));
    } else {
        /* Reject before shifting if the result cannot fit in 256 bits. */
        int mbits = 0;
        uint32_t x = m;
        while (x) { mbits++; x >>= 1; }
        if (mbits + 8 * ((int)e - 3) > 256) return RUPX_ERR_BAD_TARGET;
        rupx_u256_from_u64(t, m);
        rupx_u256_shl(t, t, 8 * (e - 3));
    }
    return rupx_u256_is_zero(t) ? RUPX_ERR_BAD_TARGET : RUPX_OK;
}

uint32_t rupx_compact_encode(const rupx_u256 *t) {
    uint32_t size = (uint32_t)(rupx_u256_bits(t) + 7) / 8, m;
    rupx_u256 x;
    if (size <= 3) {
        rupx_u256_shl(&x, t, 8 * (3 - size));
    } else {
        rupx_u256_shr(&x, t, 8 * (size - 3));
    }
    m = x.w[0] & 0x00ffffff;
    if (m & 0x00800000) {
        m >>= 8;
        size++;
    }
    return size << 24 | m;
}

void rupx_work(const rupx_u256 *target, rupx_u256 *work) {
    /* floor(2^256 / (t + 1)) = floor((2^256 − 1 − t) / (t + 1)) + 1, which stays in 256 bits. */
    rupx_u256 not_t, t1, one;
    int i;
    for (i = 0; i < 8; i++) not_t.w[i] = ~target->w[i];
    rupx_u256_from_u64(&one, 1);
    rupx_u256_add(&t1, target, &one);
    if (rupx_u256_is_zero(&t1)) { /* target = 2^256 − 1: work 1 */
        *work = one;
        return;
    }
    rupx_u256_div(work, &not_t, &t1);
    rupx_u256_add(work, work, &one);
}

uint32_t rupx_lwma_next(const uint64_t *ts, const uint32_t *tg, size_t n, uint32_t pow_limit) {
    const int64_t T = RUPX_TARGET_SPACING, N = RUPX_LWMA_N;
    const uint64_t k = (uint64_t)(N * (N + 1) * T / 2);
    rupx_u256 limit, sum, next;
    uint64_t t = 0, prev;
    size_t L;
    int64_t j;

    rupx_compact_decode(pow_limit, &limit);
    if (n == 0 || n - 1 < (size_t)N) return pow_limit;
    L = n - 1;
    prev = ts[L - (size_t)N];
    rupx_u256_zero(&sum);
    for (j = 1; j <= N; j++) {
        size_t i = L - (size_t)N + (size_t)j;
        uint64_t this_ts = ts[i] > prev ? ts[i] : prev + 1;
        uint64_t solve = this_ts - prev;
        rupx_u256 target, part;
        if (solve > (uint64_t)(6 * T)) solve = (uint64_t)(6 * T);
        t += (uint64_t)j * solve;
        prev = this_ts;
        /* Targets in history passed BAD_TARGET checks when their blocks were accepted. */
        rupx_compact_decode(tg[i], &target);
        rupx_u256_div_u64(&part, &target, k * (uint64_t)N);
        rupx_u256_add(&sum, &sum, &part);
    }
    if (rupx_u256_mul_u64(&next, &sum, t) || rupx_u256_cmp(&next, &limit) > 0) next = limit;
    return rupx_compact_encode(&next);
}

uint64_t rupx_mtp(const uint64_t *ts, uint32_t h) {
    uint64_t w[RUPX_MTP_WINDOW];
    uint32_t start = h >= RUPX_MTP_WINDOW - 1 ? h - (RUPX_MTP_WINDOW - 1) : 0;
    size_t n = 0, i, j;
    for (i = start; i <= h; i++) w[n++] = ts[i];
    for (i = 1; i < n; i++) /* insertion sort: at most 11 items */
        for (j = i; j > 0 && w[j - 1] > w[j]; j--) {
            uint64_t x = w[j];
            w[j] = w[j - 1];
            w[j - 1] = x;
        }
    return w[n / 2];
}

uint32_t rupx_seed_height(uint32_t h) {
    return h <= 2048 + 64 ? 0 : (h - 64 - 1) & ~(uint32_t)(2048 - 1);
}
