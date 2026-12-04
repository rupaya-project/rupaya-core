/* T036: SPEC.md §4 against tests/vectors/block.hex and merkle.hex. */
#include "rupx/block.h"
#include "rupx/error.h"
#include "rupx_test.h"
#include "vectors.h"

#define CAP 64
static rupx_tx txs[CAP];
static rupx_txin ins[CAP * 4];
static rupx_txout outs[CAP * 4];

static int check_block(const rupx_vector *v, void *p) {
    rupx_block b;
    int err = rupx_block_parse(&b, v->input, v->input_len, txs, CAP, ins, CAP * 4, outs, CAP * 4);
    int *n = p;
    (*n)++;
    rupx_test_checks++;
    if (v->error) {
        if (strcmp(rupx_err_name(err), v->error) != 0) {
            fprintf(stderr, "%s: expected ERR:%s got %s\n", v->name, v->error, rupx_err_name(err));
            rupx_test_failures++;
        }
    } else {
        uint8_t hash[32];
        if (err != RUPX_OK) {
            fprintf(stderr, "%s: unexpected %s\n", v->name, rupx_err_name(err));
            rupx_test_failures++;
            return 0;
        }
        rupx_block_hash(&b.header, hash);
        if (memcmp(hash, v->expected, 32) != 0) {
            fprintf(stderr, "%s: block hash mismatch\n", v->name);
            rupx_test_failures++;
        }
    }
    return 0;
}

RUPX_TEST(test_block_vectors) {
    int n = 0;
    RUPX_CHECK_EQ_INT(rupx_vectors_load(RUPX_VECTOR_DIR "/block.hex", check_block, &n), 14);
    RUPX_CHECK_EQ_INT(n, 14);
}

RUPX_TEST(test_block_too_large) {
    static uint8_t big[RUPX_MAX_BLOCK_SIZE + 1];
    rupx_block b;
    RUPX_CHECK_EQ_INT(rupx_block_parse(&b, big, sizeof big, txs, CAP, ins, CAP * 4, outs, CAP * 4),
                      RUPX_ERR_BLOCK_TOO_LARGE);
}

typedef struct {
    const uint8_t *leaves;
} leaf_ctx;

static void get_leaf(void *p, size_t i, uint8_t out[32]) {
    memcpy(out, ((leaf_ctx *)p)->leaves + 32 * i, 32);
}

static int check_merkle(const rupx_vector *v, void *p) {
    leaf_ctx c;
    uint8_t root[32];
    int *n = p;
    c.leaves = v->input;
    rupx_merkle_root(get_leaf, &c, v->input_len / 32, root);
    RUPX_CHECK_EQ_BYTES(root, v->expected, 32);
    (*n)++;
    return 0;
}

RUPX_TEST(test_merkle_vectors) {
    int n = 0;
    RUPX_CHECK_EQ_INT(rupx_vectors_load(RUPX_VECTOR_DIR "/merkle.hex", check_merkle, &n), 10);
    RUPX_CHECK_EQ_INT(n, 10);
}

/* §4.2 proofs: the path matches the reference, verifies, and fails for a wrong position, a wrong
 * sibling, a wrong leaf, a truncated path and an out-of-range index. (A size with the same tree
 * shape gives the same root, as in RFC 9162: the root, not the claimed size, proves inclusion.) */
static int check_proof(const rupx_vector *v, void *p) {
    rupx_reader r;
    uint64_t n, m;
    leaf_ctx c;
    uint8_t path[RUPX_MERKLE_MAX_PATH][32], root[32], bad[32];
    size_t len, i;
    int err, *count = p;
    rupx_reader_init(&r, v->input, v->input_len);
    rupx_read_varint(&r, &n);
    rupx_read_varint(&r, &m);
    c.leaves = v->input + r.pos;
    RUPX_CHECK_EQ_INT((long)rupx_reader_remaining(&r), (long)(32 * n));
    rupx_merkle_root(get_leaf, &c, (size_t)n, root);
    len = rupx_merkle_path(get_leaf, &c, (size_t)n, (size_t)m, path, RUPX_MERKLE_MAX_PATH, &err);
    RUPX_CHECK_EQ_INT(err, RUPX_OK);
    RUPX_CHECK_EQ_INT((long)(len * 32), (long)v->expected_len);
    for (i = 0; i < len; i++) RUPX_CHECK_EQ_BYTES(path[i], v->expected + 32 * i, 32);
    RUPX_CHECK(rupx_merkle_verify(c.leaves + 32 * m, (size_t)m, (size_t)n, (const uint8_t(*)[32])path, len, root));
    memset(bad, 0x5a, 32);
    RUPX_CHECK(!rupx_merkle_verify(bad, (size_t)m, (size_t)n, (const uint8_t(*)[32])path, len, root));
    RUPX_CHECK(!rupx_merkle_verify(c.leaves + 32 * m, (size_t)n, (size_t)n, (const uint8_t(*)[32])path, len, root));
    if (len) {
        RUPX_CHECK(!rupx_merkle_verify(c.leaves + 32 * m, ((size_t)m + 1) % (size_t)n, (size_t)n,
                                       (const uint8_t(*)[32])path, len, root));
        RUPX_CHECK(!rupx_merkle_verify(c.leaves + 32 * m, (size_t)m, (size_t)n, (const uint8_t(*)[32])path, len - 1, root));
        path[0][0] ^= 1;
        RUPX_CHECK(!rupx_merkle_verify(c.leaves + 32 * m, (size_t)m, (size_t)n, (const uint8_t(*)[32])path, len, root));
    }
    RUPX_CHECK_EQ_INT((long)rupx_merkle_path(get_leaf, &c, (size_t)n, (size_t)n, path, RUPX_MERKLE_MAX_PATH, &err), 0L);
    RUPX_CHECK_EQ_INT(err, RUPX_ERR_RANGE);
    (*count)++;
    return 0;
}

RUPX_TEST(test_merkle_proofs) {
    int n = 0;
    RUPX_CHECK_EQ_INT(rupx_vectors_load(RUPX_VECTOR_DIR "/merkle_proof.hex", check_proof, &n), 39);
    RUPX_CHECK_EQ_INT(n, 39);
}

int main(void) {
    RUPX_RUN(test_merkle_proofs);
    RUPX_RUN(test_block_vectors);
    RUPX_RUN(test_block_too_large);
    RUPX_RUN(test_merkle_vectors);
    return RUPX_TEST_RESULT();
}
