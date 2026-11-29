/* T042: SPEC.md §5.4 RandomX against the official vectors, and the hash ≤ target comparison. */
#include "rupx/consensus.h"
#include "rupx/pow.h"
#include "rupx_test.h"
#include "vectors.h"

#include <stdlib.h>

static int check(const rupx_vector *v, void *p) {
    uint8_t out[32];
    size_t key_len = v->input[0];
    int *n = p;
    RUPX_CHECK_EQ_INT(rupx_pow_hash(v->input + 1, key_len, v->input + 1 + key_len,
                                    v->input_len - 1 - key_len, out), 0);
    if (memcmp(out, v->expected, 32) != 0) {
        fprintf(stderr, "%s: RandomX hash mismatch\n", v->name);
        rupx_test_failures++;
    }
    rupx_test_checks++;
    (*n)++;
    return 0;
}

RUPX_TEST(test_randomx_vectors) {
    int n = 0;
    RUPX_CHECK_EQ_INT(rupx_vectors_load(RUPX_VECTOR_DIR "/randomx.hex", check, &n), 6);
}

RUPX_TEST(test_hash_meets_target) {
    uint8_t hash[32] = {0};
    rupx_u256 target;
    rupx_compact_decode(0x1f00ffff, &target); /* 0xffff << 224 */
    hash[28] = 0xff; hash[29] = 0xff;                            /* exactly the target (LE) */
    RUPX_CHECK(rupx_pow_meets_target(hash, &target));
    hash[0] = 1;                                                 /* target + 1 */
    RUPX_CHECK(!rupx_pow_meets_target(hash, &target));
    memset(hash, 0, 32);
    RUPX_CHECK(rupx_pow_meets_target(hash, &target));
}

/* T076: every miner thread computes the same hashes as the reference path, and grinding finds a
 * nonce that verifies independently. Fast mode (2 GiB) only when RUPX_TEST_FAST=1. */
RUPX_TEST(test_miner_threads) {
    static const uint8_t key[12] = {'t', 'e', 's', 't', ' ', 'k', 'e', 'y', ' ', '0', '0', '0'};
    static const char msg[] = "This is a test";
    uint8_t ref[32], got[32], core[88];
    rupx_u256 target;
    unsigned t;
    rupx_pow_miner *m = rupx_pow_miner_create(key, sizeof key, 4, getenv("RUPX_TEST_FAST") != NULL);
    RUPX_CHECK(m != NULL);
    if (!m) return;
    rupx_pow_hash(key, sizeof key, (const uint8_t *)msg, sizeof msg - 1, ref);
    for (t = 0; t < rupx_pow_miner_threads(m); t++) {
        rupx_pow_miner_hash(m, t, (const uint8_t *)msg, sizeof msg - 1, got);
        RUPX_CHECK_EQ_BYTES(got, ref, 32);
    }
    memset(core, 0x5a, sizeof core);
    rupx_compact_decode(0x2000ffff, &target); /* about 1 in 128 hashes qualifies */
    RUPX_CHECK(rupx_pow_grind(m, core, &target, 100000, NULL));
    rupx_pow_hash(key, sizeof key, core, 88, got);
    RUPX_CHECK(rupx_pow_meets_target(got, &target));
    printf("miner: %u threads, %s mode\n", rupx_pow_miner_threads(m), rupx_pow_miner_is_fast(m) ? "fast" : "light");
    rupx_pow_miner_free(m);
}

int main(void) {
    RUPX_RUN(test_miner_threads);
    RUPX_RUN(test_randomx_vectors);
    RUPX_RUN(test_hash_meets_target);
    rupx_pow_release();
    return RUPX_TEST_RESULT();
}
