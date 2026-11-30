/* T121 / SC-008 (US7 acceptance 2): after a sudden 90% drop in hashrate, the average block time
 * returns to within 20% of 120 s within 100 blocks.
 *
 * Consensus-level: the real rupx_lwma_next sets every target, and each block's solve time is drawn
 * as mining really behaves, exponential with mean (2^256 / target) / hashrate. Averaged over many
 * random seeds, since one chain is noise. Prints the recovery curve; exits non-zero on failure. */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>

#include "rupx/consensus.h"

#define WARM 1000  /* blocks at full hashrate first, so difficulty has settled */
#define AFTER 300  /* blocks watched after the drop */
#define SEEDS 400
#define H0 1.0e6   /* hashes per second before the drop; 1e5 after */

static uint64_t rng;

static double uniform(void) { /* xorshift64*, in (0, 1) */
    rng ^= rng >> 12;
    rng ^= rng << 25;
    rng ^= rng >> 27;
    return ((double)((rng * 2685821657736338717ULL) >> 11) + 0.5) / 9007199254740992.0;
}

static double target_of(uint32_t c) { /* §5.2 compact -> value, as a double */
    return (double)(c & 0x007fffff) * ldexp(1.0, 8 * ((int)(c >> 24) - 3));
}

int main(void) {
    static uint64_t ts[WARM + AFTER + 1];
    static uint32_t tg[WARM + AFTER + 1];
    static double sum[AFTER];
    int s, h, k, fails = 0;
    double before = 0;
    for (s = 0; s < SEEDS; s++) {
        rng = 0x9E3779B97F4A7C15ULL * (uint64_t)(s + 1);
        ts[0] = 1700000000;
        tg[0] = RUPX_POW_LIMIT_MAINNET;
        for (h = 1; h <= WARM + AFTER; h++) {
            double rate = h <= WARM ? H0 : H0 / 10, mean, t;
            tg[h] = rupx_lwma_next(ts, tg, (size_t)h, RUPX_POW_LIMIT_MAINNET);
            mean = ldexp(1.0, 256) / target_of(tg[h]) / rate;
            t = -log(uniform()) * mean;
            ts[h] = ts[h - 1] + (uint64_t)(t + 0.5);
            if (h > WARM) sum[h - WARM - 1] += t;
            else if (h > WARM - 200) before += t;
        }
    }
    before /= 200.0 * SEEDS;
    printf("mean block time before the drop: %.1f s\n", before);
    printf("after a 90%% drop (mean over %d seeds, per 20-block window):\n", SEEDS);
    for (k = 0; k < AFTER; k += 20) {
        double m = 0;
        for (h = k; h < k + 20; h++) m += sum[h] / SEEDS;
        m /= 20;
        printf("  blocks %3d-%3d: %6.1f s%s\n", k + 1, k + 20, m,
               k + 20 <= 100 && k + 20 > 80 ? (m >= 96 && m <= 144 ? "  <- SC-008 window: ok" : "  <- SC-008 window: FAIL") : "");
        if (k + 20 == 100 && (m < 96 || m > 144)) fails++;
        if (k >= 100 && (m < 96 || m > 144)) fails++; /* and it stays there */
    }
    if (before < 108 || before > 132) fails++;
    printf("%s\n", fails ? "FAIL: SC-008 not met" : "SC-008 met: back within 20% of 120 s by block 100, and stays");
    return fails ? 1 : 0;
}
