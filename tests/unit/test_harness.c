/* Self-test for the test runner and the vector loader (T007, T008). */
#include "rupx_test.h"
#include "vectors.h"

typedef struct {
    int seen;
    int ok;
} collect_ctx;

static int collect(const rupx_vector *v, void *p) {
    collect_ctx *c = p;
    static const uint8_t zero[] = {0x00}, ff[] = {0x0a, 0xff};
    c->seen++;
    if (strcmp(v->name, "empty_input") == 0)
        c->ok += v->input_len == 0 && v->expected_len == 1 && memcmp(v->expected, zero, 1) == 0;
    else if (strcmp(v->name, "simple") == 0)
        c->ok += v->input_len == 2 && memcmp(v->input, ff, 2) == 0 && v->error == NULL;
    else if (strcmp(v->name, "error_case") == 0)
        c->ok += v->expected == NULL && strcmp(v->error, "NONMINIMAL_VARINT") == 0;
    return 0;
}

static int never_called(const rupx_vector *v, void *p) {
    (void)v; (void)p;
    return 0;
}

RUPX_TEST(test_hex_decode) {
    uint8_t out[4];
    RUPX_CHECK_EQ_INT(rupx_hex_decode("00ff", 4, out, sizeof out), 2);
    RUPX_CHECK_EQ_INT(out[1], 0xff);
    RUPX_CHECK_EQ_INT(rupx_hex_decode("0", 1, out, sizeof out), -1);        /* odd length */
    RUPX_CHECK_EQ_INT(rupx_hex_decode("zz", 2, out, sizeof out), -1);       /* bad digit */
    RUPX_CHECK_EQ_INT(rupx_hex_decode("0011223344", 10, out, 4), -1);       /* overflow */
}

RUPX_TEST(test_load_selftest_vectors) {
    collect_ctx c = {0, 0};
    RUPX_CHECK_EQ_INT(rupx_vectors_load(RUPX_VECTOR_DIR "/selftest.hex", collect, &c), 3);
    RUPX_CHECK_EQ_INT(c.seen, 3);
    RUPX_CHECK_EQ_INT(c.ok, 3);
}

RUPX_TEST(test_malformed_and_missing) {
    RUPX_CHECK_EQ_INT(rupx_vectors_load(RUPX_VECTOR_DIR "/selftest_bad.hex", never_called, NULL), -2);
    RUPX_CHECK_EQ_INT(rupx_vectors_load(RUPX_VECTOR_DIR "/does_not_exist.hex", never_called, NULL), -1);
}

int main(void) {
    RUPX_RUN(test_hex_decode);
    RUPX_RUN(test_load_selftest_vectors);
    RUPX_RUN(test_malformed_and_missing);
    return RUPX_TEST_RESULT();
}
