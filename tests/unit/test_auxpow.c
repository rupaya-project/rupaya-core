/* T120/T123: SPEC.md §5.5 against tests/vectors/auxpow.hex, and the Monero side against Monero
 * mainnet block 3,000,000 itself: its published miner tx id and block id, and its real RandomX
 * proof of work at its real difficulty. */
#include "rupx/auxpow.h"
#include "rupx/error.h"
#include "rupx/pow.h"
#include "rupx_test.h"
#include "vectors.h"

__extension__ typedef unsigned __int128 u128; /* GCC and clang; -pedantic needs __extension__ */

static int check_vec(const rupx_vector *v, void *p) {
    uint8_t blob[RUPX_MONERO_BLOB_MAX], seed[32];
    size_t blen;
    int *n = p, err;
    err = rupx_auxpow_check(v->input + 64, v->input_len - 64, v->input, v->input + 32, blob, &blen, seed);
    if (v->error ? strcmp(rupx_err_name(err), v->error) != 0 : (err != RUPX_OK || blen != v->expected_len ||
                                                                memcmp(blob, v->expected, blen) != 0)) {
        fprintf(stderr, "%s: got %s\n", v->name, rupx_err_name(err));
        rupx_test_failures++;
    }
    rupx_test_checks++;
    (*n)++;
    return 0;
}

RUPX_TEST(test_auxpow_vectors) {
    int n = 0;
    RUPX_CHECK_EQ_INT(rupx_vectors_load(RUPX_VECTOR_DIR "/auxpow.hex", check_vec, &n), 22);
    RUPX_CHECK_EQ_INT(n, 22);
}

static void unhex(const char *s, uint8_t *o) {
    while (*s) {
        unsigned v;
        sscanf(s, "%2x", &v);
        *o++ = (uint8_t)v;
        s += 2;
    }
}

RUPX_TEST(test_keccak) {
    uint8_t out[32], want[32];
    rupx_keccak256((const uint8_t *)"", 0, out);
    unhex("c5d2460186f7233c927e7db2dcc703c0e500b653ca82273b7bfad8045d85a470", want);
    RUPX_CHECK_EQ_BYTES(out, want, 32);
    rupx_keccak256((const uint8_t *)"abc", 3, out);
    unhex("4e03657aea45a94fc7d47ba826c8d667c0d1e6e33a64a036ec44f58fa12d6c45", want);
    RUPX_CHECK_EQ_BYTES(out, want, 32);
}

/* The as-mined vector's miner tx and block, checked against what Monero published for them. */
RUPX_TEST(test_monero_block_3000000) {
    static const char *blob_hex =
        "1010dea6caa906cc64d29f62794dbb5309732f74447d88389198cfbf86a499bd5b4b5347bc43ae2b8000313cc88694451e92299e5283b2c519"
        "85e5c0d31b8d910f53d9a8b167a24e7bdf0626";
    uint8_t blob[100], pre[101], id[32], want[32], seed[32], h[32];
    size_t n = strlen(blob_hex) / 2, i;
    u128 acc = 0;
    unhex(blob_hex, blob);
    pre[0] = (uint8_t)n; /* varint(len(blob)): n < 128 */
    memcpy(pre + 1, blob, n);
    rupx_keccak256(pre, n + 1, id);
    unhex("d29c51c4354a396f370335035540fc94372bd277c2f65b50cc5bd2608a92c69c", want);
    RUPX_CHECK_EQ_BYTES(id, want, 32); /* Monero's published block id */
    unhex("3c512c1a6e8210e985b47e855eaf93af952abb61b9bd032872a376910ba7d448", seed);
    RUPX_CHECK_EQ_INT(rupx_pow_hash(seed, 32, blob, n, h), 0);
    for (i = 0; i < 4; i++) { /* Monero check_hash: hash (LE) * difficulty must not overflow 2^256 */
        uint64_t w = 0;
        int b;
        for (b = 7; b >= 0; b--) w = w << 8 | h[8 * i + (size_t)b];
        acc = (u128)w * 308739704685ULL + (acc >> 64);
    }
    RUPX_CHECK((uint64_t)(acc >> 64) == 0);
}

RUPX_TEST(test_tree_paths) {
    static uint8_t leaves[40][32], path[32][32];
    uint8_t root[32], got[32];
    size_t n, i, len;
    for (n = 1; n <= 40; n++) {
        for (i = 0; i < n; i++) memset(leaves[i], (int)(i * 7 + n), 32);
        len = rupx_monero_tree_path((const uint8_t(*)[32])leaves, n, 0, path);
        RUPX_CHECK(rupx_monero_root_from_path(leaves[0], 0, n, (const uint8_t(*)[32])path, len, root));
        for (i = 1; i < n; i++) {
            len = rupx_monero_tree_path((const uint8_t(*)[32])leaves, n, i, path);
            RUPX_CHECK(rupx_monero_root_from_path(leaves[i], i, n, (const uint8_t(*)[32])path, len, got));
            RUPX_CHECK(memcmp(got, root, 32) == 0);
        }
    }
}

int main(void) {
    RUPX_RUN(test_keccak);
    RUPX_RUN(test_auxpow_vectors);
    RUPX_RUN(test_tree_paths);
    RUPX_RUN(test_monero_block_3000000);
    return RUPX_TEST_RESULT();
}
