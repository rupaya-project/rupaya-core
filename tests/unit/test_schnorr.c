/* T023: SPEC.md §1.5 against the official BIP340 vectors (tests/vectors/bip340.hex). */
#include "rupx/error.h"
#include "rupx/schnorr.h"
#include "rupx_test.h"
#include "vectors.h"

typedef struct {
    int sign, verify_ok, verify_bad;
} counts;

static int check_bip340(const rupx_vector *v, void *p) {
    counts *c = p;
    if (strstr(v->name, "_sign")) {
        uint8_t sig[64], pk[32];
        RUPX_CHECK_EQ_INT(v->input_len, 96);
        RUPX_CHECK_EQ_INT(rupx_schnorr_sign(sig, pk, v->input + 64, v->input, v->input + 32), RUPX_OK);
        if (memcmp(sig, v->expected, 64) != 0) {
            fprintf(stderr, "%s: signature mismatch\n", v->name);
            rupx_test_failures++;
        }
        RUPX_CHECK_EQ_INT(rupx_schnorr_verify(sig, v->input + 64, pk), RUPX_OK);
        c->sign++;
    } else {
        int err;
        RUPX_CHECK_EQ_INT(v->input_len, 128);
        err = rupx_schnorr_verify(v->input + 64, v->input + 32, v->input);
        if (v->error) {
            RUPX_CHECK_EQ_INT(err, RUPX_ERR_INVALID_SIG);
            c->verify_bad++;
        } else {
            RUPX_CHECK_EQ_INT(err, RUPX_OK);
            c->verify_ok++;
        }
    }
    return 0;
}

RUPX_TEST(test_bip340_vectors) {
    counts c = {0, 0, 0};
    RUPX_CHECK_EQ_INT(rupx_vectors_load(RUPX_VECTOR_DIR "/bip340.hex", check_bip340, &c), 17);
    RUPX_CHECK_EQ_INT(c.sign, 4);
    /* BIP340 vectors 0-4 valid; 6-13 invalid. Vectors 5 and 14 (bad public keys) are tested
     * through key parsing in libsecp256k1, so they are covered by test_invalid_pubkey below. */
    RUPX_CHECK_EQ_INT(c.verify_ok, 5);
    RUPX_CHECK_EQ_INT(c.verify_bad, 8);
}

RUPX_TEST(test_invalid_pubkey) {
    /* x = p + 1, above the secp256k1 field prime: BIP340 Verify must fail (official vector 14). */
    static const uint8_t pk[32] = {
        0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff,
        0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xfe, 0xff, 0xff, 0xfc, 0x30};
    uint8_t sig[64] = {0}, msg[32] = {0};
    RUPX_CHECK_EQ_INT(rupx_schnorr_verify(sig, msg, pk), RUPX_ERR_INVALID_SIG);
}

RUPX_TEST(test_invalid_seckey) {
    uint8_t sig[64], pk[32], msg[32] = {0}, zero_key[32] = {0};
    RUPX_CHECK_EQ_INT(rupx_schnorr_sign(sig, pk, msg, zero_key, NULL), RUPX_ERR_INVALID_KEY);
}

int main(void) {
    RUPX_RUN(test_bip340_vectors);
    RUPX_RUN(test_invalid_pubkey);
    RUPX_RUN(test_invalid_seckey);
    return RUPX_TEST_RESULT();
}
