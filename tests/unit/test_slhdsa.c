/* SPEC.md §1.5 SLH-DSA-SHA2-128s against tests/vectors/slhdsa_nist.hex and slhdsa.hex. */
#include "rupx/encoding.h"
#include "rupx/error.h"
#include "rupx/slhdsa.h"
#include "rupx_test.h"
#include "vectors.h"

typedef struct { int kg, sign, ok, bad; } counts;

static int msg_at(const uint8_t *p, size_t len, size_t *off, const uint8_t **msg, size_t *mlen) {
    rupx_reader r;
    uint64_t n;
    rupx_reader_init(&r, p, len);
    if (rupx_read_varint(&r, &n) || rupx_reader_remaining(&r) < n) return 0;
    *msg = p + r.pos; *mlen = (size_t)n; *off = r.pos + (size_t)n;
    return 1;
}

static int check(const rupx_vector *v, void *p) {
    counts *c = p;
    if (strstr(v->name, "_kg_") || strstr(v->name, "_keygen_")) {
        uint8_t pk[32], sk[64];
        RUPX_CHECK_EQ_INT(v->input_len, 48);
        rupx_slhdsa_keygen(v->input, pk, sk);
        RUPX_CHECK(memcmp(pk, v->expected, 32) == 0 && memcmp(sk, v->expected + 32, 64) == 0);
        c->kg++;
    } else if (strstr(v->name, "_sign_")) {
        static uint8_t sig[RUPX_SLHDSA_SIG_LEN];
        const uint8_t *m; size_t ml, off;
        RUPX_CHECK(msg_at(v->input + 64, v->input_len - 64, &off, &m, &ml));
        rupx_slhdsa_sign(v->input, m, ml, sig);
        RUPX_CHECK(memcmp(sig, v->expected, RUPX_SLHDSA_SIG_LEN) == 0);
        RUPX_CHECK_EQ_INT(rupx_slhdsa_verify(v->input + 32 /* sk holds PK.seed||PK.root at 32 */, m, ml, sig), RUPX_OK);
        c->sign++;
    } else {
        const uint8_t *m; size_t ml, off;
        RUPX_CHECK(msg_at(v->input + 32, v->input_len - 32, &off, &m, &ml));
        RUPX_CHECK_EQ_INT(v->input_len, 32 + off + RUPX_SLHDSA_SIG_LEN);
        RUPX_CHECK_EQ_INT(rupx_slhdsa_verify(v->input, m, ml, v->input + 32 + off),
                          v->error ? RUPX_ERR_INVALID_SIG : RUPX_OK);
        if (v->error) c->bad++; else c->ok++;
    }
    return 0;
}

RUPX_TEST(test_slhdsa_ours) {
    counts c = {0, 0, 0, 0};
    RUPX_CHECK_EQ_INT(rupx_vectors_load(RUPX_VECTOR_DIR "/slhdsa.hex", check, &c), 14);
    RUPX_CHECK_EQ_INT(c.kg, 2);
    RUPX_CHECK_EQ_INT(c.sign, 2);
    RUPX_CHECK_EQ_INT(c.ok, 2);
    RUPX_CHECK_EQ_INT(c.bad, 8);
}

RUPX_TEST(test_slhdsa_nist) {
    counts c = {0, 0, 0, 0};
    RUPX_CHECK_EQ_INT(rupx_vectors_load(RUPX_VECTOR_DIR "/slhdsa_nist.hex", check, &c), 14);
    RUPX_CHECK_EQ_INT(c.kg, 10);
    RUPX_CHECK_EQ_INT(c.sign, 1);
    RUPX_CHECK_EQ_INT(c.ok, 2);
    RUPX_CHECK_EQ_INT(c.bad, 1);
}

int main(void) {
    RUPX_RUN(test_slhdsa_ours);
    RUPX_RUN(test_slhdsa_nist);
    return RUPX_TEST_RESULT();
}
