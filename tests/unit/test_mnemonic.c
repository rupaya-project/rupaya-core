/* T060: official BIP39 vectors (vendored trezor-crypto), bech32m checksum vectors (BIP173/350),
 * and the RUPX wallet-key vectors (entropy -> keys -> address, SPEC.md §9.1). */
#include "bip39.h"
#include "keys.h"
#include "rupx/bech32m.h"
#include "rupx/error.h"
#include "rupx_test.h"
#include "vectors.h"

static int check_bip39(const rupx_vector *v, void *p) {
    char phrase[512];
    size_t mlen = v->expected_len - 64;
    uint8_t seed[64];
    const char *m;
    int *n = p;
    memcpy(phrase, v->expected, mlen);
    phrase[mlen] = '\0';
    m = mnemonic_from_data(v->input, v->input_len);
    RUPX_CHECK(m && strcmp(m, phrase) == 0);
    mnemonic_clear();
    RUPX_CHECK(mnemonic_check(phrase));
    mnemonic_to_seed(phrase, "TREZOR", seed, NULL);
    RUPX_CHECK_EQ_BYTES(seed, v->expected + mlen, 64);
    (*n)++;
    return 0;
}

static int check_bech32(const rupx_vector *v, void *p) {
    int err = rupx_bech32m_verify((const char *)v->input, v->input_len, 90), *n = p;
    if ((err == RUPX_OK) != (v->error == NULL)) {
        fprintf(stderr, "%s: bech32m verify gave %s\n", v->name, rupx_err_name(err));
        rupx_test_failures++;
    }
    rupx_test_checks++;
    (*n)++;
    return 0;
}

static int check_keys(const rupx_vector *v, void *p) {
    rupx_wallet_keys k, k2;
    char addr[RUPX_ADDRESS_MAX], phrase[512];
    size_t alen = v->expected_len - 96;
    uint8_t s[33], sp[33];
    int *n = p;
    RUPX_CHECK_EQ_INT(rupx_keys_from_entropy(v->input, &k), RUPX_OK);
    RUPX_CHECK_EQ_BYTES(k.spend, v->expected, 32);
    RUPX_CHECK_EQ_BYTES(k.scan, v->expected + 32, 32);
    RUPX_CHECK_EQ_BYTES(k.mining, v->expected + 64, 32);
    RUPX_CHECK_EQ_INT(rupx_address_encode(RUPX_NET_REGTEST, k.B_scan, k.B_spend, addr, sizeof addr), RUPX_OK);
    RUPX_CHECK(strlen(addr) == alen && memcmp(addr, v->expected + 96, alen) == 0);
    /* Round trips: address decodes to the keys; the phrase restores the same wallet. */
    RUPX_CHECK_EQ_INT(rupx_address_decode(RUPX_NET_REGTEST, addr, s, sp), RUPX_OK);
    RUPX_CHECK(memcmp(s, k.B_scan, 33) == 0 && memcmp(sp, k.B_spend, 33) == 0);
    RUPX_CHECK_EQ_INT(rupx_address_decode(RUPX_NET_MAINNET, addr, s, sp), RUPX_ERR_BAD_ADDRESS); /* wrong net */
    addr[10] ^= 1;
    RUPX_CHECK_EQ_INT(rupx_address_decode(RUPX_NET_REGTEST, addr, s, sp), RUPX_ERR_BAD_ADDRESS); /* typo */
    rupx_keys_mnemonic(v->input, phrase, sizeof phrase);
    RUPX_CHECK_EQ_INT(rupx_keys_from_mnemonic(phrase, &k2), RUPX_OK);
    RUPX_CHECK(memcmp(k2.spend, k.spend, 32) == 0);
    phrase[3] = phrase[3] == 'a' ? 'b' : 'a';
    RUPX_CHECK_EQ_INT(rupx_keys_from_mnemonic(phrase, &k2), RUPX_ERR_BAD_MNEMONIC);
    (*n)++;
    return 0;
}

static int check_pq(const rupx_vector *v, void *p) {
    uint8_t pk[32], sk[64];
    rupx_wallet_keys k;
    uint32_t i = (uint32_t)v->input[64] | (uint32_t)v->input[65] << 8 | (uint32_t)v->input[66] << 16 |
                 (uint32_t)v->input[67] << 24;
    (void)p;
    memset(&k, 0, sizeof k);
    memcpy(k.seed, v->input, 64);
    RUPX_CHECK_EQ_INT(rupx_keys_pq(&k, i, pk, sk), RUPX_OK);
    RUPX_CHECK(memcmp(pk, v->expected, 32) == 0 && memcmp(sk, v->expected + 32, 64) == 0);
    return 0;
}

RUPX_TEST(test_pq_keys) {
    RUPX_CHECK_EQ_INT(rupx_vectors_load(RUPX_VECTOR_DIR "/pq_keys.hex", check_pq, NULL), 3);
}

/* keys_from_entropy must keep the BIP39 seed (it feeds the savings keys). */
RUPX_TEST(test_keys_keep_seed) {
    uint8_t ent[32], seed[64];
    rupx_wallet_keys k;
    const char *m;
    memset(ent, 7, 32);
    m = mnemonic_from_data(ent, 32);
    RUPX_CHECK(m != NULL);
    mnemonic_to_seed(m, "", seed, NULL);
    mnemonic_clear();
    RUPX_CHECK_EQ_INT(rupx_keys_from_entropy(ent, &k), RUPX_OK);
    RUPX_CHECK_EQ_BYTES(k.seed, seed, 64);
}

RUPX_TEST(test_vectors) {
    int a = 0, b = 0, c = 0;
    RUPX_CHECK_EQ_INT(rupx_vectors_load(RUPX_VECTOR_DIR "/bip39.hex", check_bip39, &a), 24);
    RUPX_CHECK_EQ_INT(rupx_vectors_load(RUPX_VECTOR_DIR "/bech32m.hex", check_bech32, &b), 40);
    RUPX_CHECK_EQ_INT(rupx_vectors_load(RUPX_VECTOR_DIR "/wallet_keys.hex", check_keys, &c), 4);
    printf("bip39 %d, bech32 %d, wallet keys %d\n", a, b, c);
    RUPX_CHECK(a == 24 && b == 40 && c == 4);
}

int main(void) {
    RUPX_RUN(test_vectors);
    RUPX_RUN(test_pq_keys);
    RUPX_RUN(test_keys_keep_seed);
    return RUPX_TEST_RESULT();
}
