/* SPEC.md §9 using libsecp256k1's public API (combine, tweak_add, tweak_mul, negate). */
#include "rupx/silentpay.h"

#include <string.h>

#include "rupx/error.h"
#include "rupx/hash.h"
#include "secp256k1.h"
#include "secp256k1_extrakeys.h"

/* Group order n, big-endian (for the input_hash mod n reduction). */
static const uint8_t ORDER[32] = {
    0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xfe,
    0xba, 0xae, 0xdc, 0xe6, 0xaf, 0x48, 0xa0, 0x3b, 0xbf, 0xd2, 0x5e, 0x8c, 0xd0, 0x36, 0x41, 0x41};

static secp256k1_context *ctx(void) {
    static secp256k1_context *c;
    if (!c) c = secp256k1_context_create(SECP256K1_CONTEXT_NONE); /* lives for the process */
    return c;
}

static void wipe(void *p, size_t n) {
    volatile uint8_t *v = p;
    while (n--) *v++ = 0;
}

/* x = x mod n for a 256-bit big-endian value (x < 2n always holds for a 256-bit x). */
static void reduce_mod_n(uint8_t x[32]) {
    int i, borrow = 0;
    if (memcmp(x, ORDER, 32) < 0) return;
    for (i = 31; i >= 0; i--) {
        int d = (int)x[i] - ORDER[i] - borrow;
        borrow = d < 0;
        x[i] = (uint8_t)(d + (borrow ? 256 : 0));
    }
}

static int ser33(const secp256k1_pubkey *p, uint8_t out[33]) {
    size_t len = 33;
    return secp256k1_ec_pubkey_serialize(ctx(), out, &len, p, SECP256K1_EC_COMPRESSED);
}

int rupx_sp_tweak(const uint8_t (*outpoints)[36], size_t n_outpoints, const uint8_t (*input_keys)[32],
                  size_t n_keys, uint8_t input_hash[32], uint8_t tweak[33]) {
    secp256k1_pubkey keys[64], A;
    const secp256k1_pubkey *ptrs[64];
    const uint8_t *min_op;
    uint8_t buf[36 + 33], a33[33];
    size_t i;
    if (n_keys == 0 || n_outpoints == 0) return RUPX_ERR_SP_NOT_ELIGIBLE;
    if (n_keys > 64) return RUPX_ERR_CAPACITY; /* shortcut: wallets sweep >64 inputs in several txs */
    for (i = 0; i < n_keys; i++) {
        uint8_t c[33];
        c[0] = 0x02; /* lift_x: the even-y point (BIP340) */
        memcpy(c + 1, input_keys[i], 32);
        if (!secp256k1_ec_pubkey_parse(ctx(), &keys[i], c, 33)) return RUPX_ERR_INVALID_KEY;
        ptrs[i] = &keys[i];
    }
    if (!secp256k1_ec_pubkey_combine(ctx(), &A, ptrs, n_keys)) return RUPX_ERR_SP_NOT_ELIGIBLE; /* infinity */
    min_op = outpoints[0];
    for (i = 1; i < n_outpoints; i++)
        if (memcmp(outpoints[i], min_op, 36) < 0) min_op = outpoints[i];
    ser33(&A, a33);
    memcpy(buf, min_op, 36);
    memcpy(buf + 36, a33, 33);
    rupx_tagged_hash("RUPX/sp-inputs", buf, sizeof buf, input_hash);
    reduce_mod_n(input_hash);
    if (!secp256k1_ec_seckey_verify(ctx(), input_hash)) return RUPX_ERR_SP_NOT_ELIGIBLE; /* zero */
    if (!secp256k1_ec_pubkey_tweak_mul(ctx(), &A, input_hash)) return RUPX_ERR_SP_NOT_ELIGIBLE;
    ser33(&A, tweak);
    return RUPX_OK;
}

int rupx_sp_shared_send(const uint8_t (*secrets)[32], size_t n, const uint8_t input_hash[32],
                        const uint8_t b_scan_pub[33], uint8_t shared[33]) {
    uint8_t a[32] = {0}, ai[32];
    secp256k1_pubkey B;
    size_t i;
    int ok = 1, first = 1;
    for (i = 0; i < n && ok; i++) {
        secp256k1_keypair kp;
        secp256k1_xonly_pubkey xo;
        int parity;
        memcpy(ai, secrets[i], 32);
        ok = secp256k1_keypair_create(ctx(), &kp, ai) && secp256k1_keypair_xonly_pub(ctx(), &xo, &parity, &kp);
        wipe(&kp, sizeof kp);
        if (ok && parity) ok = secp256k1_ec_seckey_negate(ctx(), ai);
        if (ok) {
            if (first) memcpy(a, ai, 32);
            else ok = secp256k1_ec_seckey_tweak_add(ctx(), a, ai);
            first = 0;
        }
    }
    ok = ok && !first && secp256k1_ec_seckey_tweak_mul(ctx(), a, input_hash) &&
         secp256k1_ec_pubkey_parse(ctx(), &B, b_scan_pub, 33) && secp256k1_ec_pubkey_tweak_mul(ctx(), &B, a) &&
         ser33(&B, shared);
    wipe(a, 32);
    wipe(ai, 32);
    return ok ? RUPX_OK : RUPX_ERR_INVALID_KEY;
}

int rupx_sp_shared_recv(const uint8_t b_scan[32], const uint8_t tweak[33], uint8_t shared[33]) {
    secp256k1_pubkey T;
    return secp256k1_ec_pubkey_parse(ctx(), &T, tweak, 33) && secp256k1_ec_pubkey_tweak_mul(ctx(), &T, b_scan) &&
                   ser33(&T, shared)
               ? RUPX_OK
               : RUPX_ERR_INVALID_KEY;
}

int rupx_sp_output(const uint8_t shared[33], uint32_t k, const uint8_t b_spend_pub[33], uint8_t xonly[32],
                   uint8_t t_k[32]) {
    uint8_t buf[37];
    secp256k1_pubkey P;
    secp256k1_xonly_pubkey xo;
    memcpy(buf, shared, 33);
    buf[33] = (uint8_t)(k >> 24); buf[34] = (uint8_t)(k >> 16); buf[35] = (uint8_t)(k >> 8); buf[36] = (uint8_t)k;
    rupx_tagged_hash("RUPX/sp-shared", buf, sizeof buf, t_k);
    if (!secp256k1_ec_seckey_verify(ctx(), t_k)) return RUPX_ERR_INVALID_KEY; /* ≥ n: negligible */
    if (!secp256k1_ec_pubkey_parse(ctx(), &P, b_spend_pub, 33) || !secp256k1_ec_pubkey_tweak_add(ctx(), &P, t_k) ||
        !secp256k1_xonly_pubkey_from_pubkey(ctx(), &xo, NULL, &P) || !secp256k1_xonly_pubkey_serialize(ctx(), xonly, &xo))
        return RUPX_ERR_INVALID_KEY;
    return RUPX_OK;
}

int rupx_sp_spend_key(const uint8_t b_spend[32], const uint8_t t_k[32], uint8_t d[32]) {
    memcpy(d, b_spend, 32);
    return secp256k1_ec_seckey_tweak_add(ctx(), d, t_k) ? RUPX_OK : RUPX_ERR_INVALID_KEY;
}

int rupx_sp_pubkey(const uint8_t sk[32], uint8_t pub[33]) {
    secp256k1_pubkey p;
    return secp256k1_ec_pubkey_create(ctx(), &p, sk) && ser33(&p, pub) ? RUPX_OK : RUPX_ERR_INVALID_KEY;
}

int rupx_sp_xonly(const uint8_t sk[32], uint8_t xonly[32]) {
    secp256k1_keypair kp;
    secp256k1_xonly_pubkey xo;
    int ok = secp256k1_keypair_create(ctx(), &kp, sk) && secp256k1_keypair_xonly_pub(ctx(), &xo, NULL, &kp) &&
             secp256k1_xonly_pubkey_serialize(ctx(), xonly, &xo);
    wipe(&kp, sizeof kp);
    return ok ? RUPX_OK : RUPX_ERR_INVALID_KEY;
}
