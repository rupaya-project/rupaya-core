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
    RUPX_CHECK_EQ_INT(rupx_vectors_load(RUPX_VECTOR_DIR "/block.hex", check_block, &n), 13);
    RUPX_CHECK_EQ_INT(n, 13);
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

int main(void) {
    RUPX_RUN(test_block_vectors);
    RUPX_RUN(test_block_too_large);
    RUPX_RUN(test_merkle_vectors);
    return RUPX_TEST_RESULT();
}
