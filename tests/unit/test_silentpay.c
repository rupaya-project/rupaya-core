/* T061: SPEC.md §9 against tests/vectors/silentpay.hex — sender outputs, receiver recovery from the
 * tweak alone, and spend keys that control the outputs. */
#include "rupx/encoding.h"
#include "rupx/error.h"
#include "rupx/silentpay.h"
#include "rupx_test.h"
#include "vectors.h"

static int check(const rupx_vector *v, void *p) {
    rupx_reader r;
    uint64_t n_in, i;
    uint8_t sks[8][32], ops[8][36], keys[8][32], b_scan[32], b_spend[32], B_scan[33], B_spend[33];
    uint8_t ih[32], tweak[33], s_send[33], s_recv[33], n_out;
    int *count = p;
    rupx_reader_init(&r, v->input, v->input_len);
    rupx_read_varint(&r, &n_in);
    if (n_in > 8) { rupx_test_failures++; return 0; }
    for (i = 0; i < n_in; i++) {
        rupx_read_raw(&r, sks[i], 32);
        rupx_read_raw(&r, ops[i], 36);
        RUPX_CHECK_EQ_INT(rupx_sp_xonly(sks[i], keys[i]), RUPX_OK);
    }
    rupx_read_raw(&r, b_scan, 32);
    rupx_read_raw(&r, b_spend, 32);
    rupx_read_u8(&r, &n_out);
    if (r.err || v->expected_len != 33 + 64u * n_out) { rupx_test_failures++; return 0; }
    rupx_sp_pubkey(b_scan, B_scan);
    rupx_sp_pubkey(b_spend, B_spend);

    RUPX_CHECK_EQ_INT(rupx_sp_tweak((const uint8_t(*)[36])ops, n_in, (const uint8_t(*)[32])keys, n_in, ih, tweak), RUPX_OK);
    RUPX_CHECK_EQ_BYTES(tweak, v->expected, 33);
    RUPX_CHECK_EQ_INT(rupx_sp_shared_send((const uint8_t(*)[32])sks, n_in, ih, B_scan, s_send), RUPX_OK);
    RUPX_CHECK_EQ_INT(rupx_sp_shared_recv(b_scan, tweak, s_recv), RUPX_OK);
    RUPX_CHECK_EQ_BYTES(s_send, s_recv, 33); /* sender and receiver agree on the shared secret */
    for (i = 0; i < n_out; i++) {
        uint8_t x[32], t[32], d[32], xd[32];
        RUPX_CHECK_EQ_INT(rupx_sp_output(s_send, (uint32_t)i, B_spend, x, t), RUPX_OK);
        RUPX_CHECK_EQ_BYTES(x, v->expected + 33 + 64 * i, 32);
        RUPX_CHECK_EQ_INT(rupx_sp_spend_key(b_spend, t, d), RUPX_OK);
        RUPX_CHECK_EQ_BYTES(d, v->expected + 33 + 64 * i + 32, 32);
        rupx_sp_xonly(d, xd);
        RUPX_CHECK_EQ_BYTES(xd, x, 32); /* d really controls the output */
    }
    (*count)++;
    return 0;
}

RUPX_TEST(test_silentpay_vectors) {
    int n = 0;
    RUPX_CHECK_EQ_INT(rupx_vectors_load(RUPX_VECTOR_DIR "/silentpay.hex", check, &n), 6);
    RUPX_CHECK_EQ_INT(n, 6);
}

RUPX_TEST(test_not_eligible) {
    uint8_t ih[32], tweak[33], op[1][36] = {{0}};
    RUPX_CHECK_EQ_INT(rupx_sp_tweak((const uint8_t(*)[36])op, 1, NULL, 0, ih, tweak), RUPX_ERR_SP_NOT_ELIGIBLE);
}

int main(void) {
    RUPX_RUN(test_silentpay_vectors);
    RUPX_RUN(test_not_eligible);
    return RUPX_TEST_RESULT();
}
