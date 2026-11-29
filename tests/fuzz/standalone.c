/* Standalone fuzz driver for builds without libFuzzer (e.g. Apple clang, plain ASan/UBSan CI).
 * Seeds from a vector file's input column, then mutates (bit flips, truncation, splice, random
 * bytes). Usage: <harness> <vectors.hex>... ; iterations from RUPX_FUZZ_ITERS (default 20000). */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "vectors.h"

int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size);

#define MAX_SEEDS 512
#define MAX_INPUT 300000

static uint8_t *seeds[MAX_SEEDS];
static size_t seed_len[MAX_SEEDS], n_seeds;
static uint64_t rng = 0x9e3779b97f4a7c15ULL;

static uint64_t next(void) {
    rng ^= rng << 13;
    rng ^= rng >> 7;
    rng ^= rng << 17;
    return rng;
}

static int add_seed(const rupx_vector *v, void *ctx) {
    (void)ctx;
    if (n_seeds < MAX_SEEDS && v->input_len <= MAX_INPUT && (seeds[n_seeds] = malloc(v->input_len + 1))) {
        memcpy(seeds[n_seeds], v->input, v->input_len);
        seed_len[n_seeds++] = v->input_len;
    }
    return 0;
}

int main(int argc, char **argv) {
    static uint8_t buf[MAX_INPUT + 64];
    long iters = getenv("RUPX_FUZZ_ITERS") ? atol(getenv("RUPX_FUZZ_ITERS")) : 20000, i;
    int k;
    for (k = 1; k < argc; k++) rupx_vectors_load(argv[k], add_seed, NULL);
    for (i = 0; i < iters; i++) {
        size_t len, j, edits;
        if (n_seeds && next() % 8) {
            size_t s = next() % n_seeds;
            len = seed_len[s];
            memcpy(buf, seeds[s], len);
        } else {
            len = next() % 512;
            for (j = 0; j < len; j++) buf[j] = (uint8_t)next();
        }
        for (edits = 1 + next() % 4; edits-- > 0;) {
            switch (next() % 4) {
            case 0: if (len) buf[next() % len] ^= (uint8_t)(1u << (next() % 8)); break;
            case 1: if (len) len = next() % len; break;                       /* truncate */
            case 2: if (len) buf[next() % len] = (uint8_t)next(); break;      /* overwrite */
            default:                                                          /* splice another seed */
                if (n_seeds && len < MAX_INPUT) {
                    size_t s = next() % n_seeds, take = seed_len[s] < 64 ? seed_len[s] : 64;
                    if (len + take <= MAX_INPUT) { memcpy(buf + len, seeds[s], take); len += take; }
                }
            }
        }
        LLVMFuzzerTestOneInput(buf, len);
    }
    printf("%ld iterations, %zu seeds: no crashes\n", iters, n_seeds);
    return 0;
}
