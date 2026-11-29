/* T042: SPEC.md §5.4 RandomX against the official vectors, and the hash ≤ target comparison. */
#include "rupx/consensus.h"
#include "rupx/pow.h"
#include "rupx_test.h"
#include "vectors.h"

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

int main(void) {
    RUPX_RUN(test_randomx_vectors);
    RUPX_RUN(test_hash_meets_target);
    rupx_pow_release();
    return RUPX_TEST_RESULT();
}
