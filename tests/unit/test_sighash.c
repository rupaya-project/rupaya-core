/* T032: SPEC.md §2.6 against tests/vectors/sighash.hex. */
#include "rupx/error.h"
#include "rupx/tx.h"
#include "rupx_test.h"
#include "vectors.h"

static rupx_txin ins[16];
static rupx_txout outs[16], spent[16];

static int check_sighash(const rupx_vector *v, void *ctx) {
    rupx_reader r;
    rupx_tx tx;
    const uint8_t *raw;
    size_t raw_len, i;
    uint64_t index;
    uint8_t got[32];
    int *count = ctx;
    rupx_reader_init(&r, v->input, v->input_len);
    RUPX_CHECK_EQ_INT(rupx_read_bytes(&r, RUPX_MAX_TX_SIZE, &raw, &raw_len), RUPX_OK);
    if (rupx_tx_parse(&tx, raw, raw_len, ins, 16, outs, 16) != RUPX_OK || tx.n_in > 16) {
        fprintf(stderr, "%s: transaction did not parse\n", v->name);
        rupx_test_failures++;
        return 0;
    }
    for (i = 0; i < tx.n_in; i++) RUPX_CHECK_EQ_INT(rupx_read_txout(&r, &spent[i]), RUPX_OK);
    RUPX_CHECK_EQ_INT(rupx_read_varint(&r, &index), RUPX_OK);
    RUPX_CHECK_EQ_INT(rupx_reader_remaining(&r), 0);
    if (r.err) { rupx_test_failures++; return 0; }
    rupx_sighash(&tx, spent, (size_t)index, got);
    if (memcmp(got, v->expected, 32) != 0) {
        fprintf(stderr, "%s: sighash mismatch\n", v->name);
        rupx_test_failures++;
    }
    rupx_test_checks++;
    (*count)++;
    return 0;
}

RUPX_TEST(test_sighash_vectors) {
    int n = 0;
    RUPX_CHECK_EQ_INT(rupx_vectors_load(RUPX_VECTOR_DIR "/sighash.hex", check_sighash, &n), 4);
    RUPX_CHECK_EQ_INT(n, 4);
}

int main(void) {
    RUPX_RUN(test_sighash_vectors);
    return RUPX_TEST_RESULT();
}
