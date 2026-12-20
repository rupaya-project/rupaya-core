#include "keys.h"

#include <string.h>

#include "bip39.h"
#include "hmac.h"
#include "memzero.h"
#include "rupx/bech32m.h"
#include "rupx/error.h"
#include "rupx/hash.h"
#include "rupx/slhdsa.h"
#include "rupx/silentpay.h"
#include "rupx/tx.h"
#include "secp256k1.h"
#include "secp256k1_extrakeys.h"

static const char *const HRP[3] = {"rupx", "trupx", "rrupx"};

static secp256k1_context *ctx(void) {
    static secp256k1_context *c;
    if (!c) c = secp256k1_context_create(SECP256K1_CONTEXT_NONE);
    return c;
}

/* BIP32 hardened child: I = HMAC-SHA512(c, 0x00 || k || ser32(i | 2^31)); k' = IL + k mod n. */
static int hardened(uint8_t k[32], uint8_t c[32], uint32_t i) {
    uint8_t msg[37], I[64];
    int ok;
    msg[0] = 0;
    memcpy(msg + 1, k, 32);
    i |= 0x80000000u;
    msg[33] = (uint8_t)(i >> 24); msg[34] = (uint8_t)(i >> 16); msg[35] = (uint8_t)(i >> 8); msg[36] = (uint8_t)i;
    hmac_sha512(c, 32, msg, sizeof msg, I);
    ok = secp256k1_ec_seckey_verify(ctx(), I) && secp256k1_ec_seckey_tweak_add(ctx(), k, I); /* IL < n, k' != 0 */
    memcpy(c, I + 32, 32);
    memzero(msg, sizeof msg);
    memzero(I, sizeof I);
    return ok ? RUPX_OK : RUPX_ERR_INVALID_KEY; /* probability ~2^-127 */
}

static int derive(const uint8_t seed[64], const uint32_t *path, size_t n, uint8_t out[32]) {
    static const char key[] = "Bitcoin seed"; /* standard BIP32 master key, for hardware wallets */
    uint8_t I[64], c[32];
    size_t j;
    int err = RUPX_OK;
    hmac_sha512((const uint8_t *)key, sizeof key - 1, seed, 64, I);
    memcpy(out, I, 32);
    memcpy(c, I + 32, 32);
    if (!secp256k1_ec_seckey_verify(ctx(), out)) err = RUPX_ERR_INVALID_KEY;
    for (j = 0; j < n && !err; j++) err = hardened(out, c, path[j]);
    memzero(I, sizeof I);
    memzero(c, sizeof c);
    return err;
}

int rupx_keys_mnemonic(const uint8_t entropy[32], char *out, size_t cap) {
    const char *m = mnemonic_from_data(entropy, 32);
    int ok = m && strlen(m) < cap;
    if (ok) strcpy(out, m);
    mnemonic_clear();
    return ok ? RUPX_OK : RUPX_ERR_BUFFER_FULL;
}

int rupx_keys_from_entropy(const uint8_t entropy[32], rupx_wallet_keys *k) {
    static const uint32_t spend[5] = {352, RUPX_COIN_TYPE, 0, 0, 0}, scan[5] = {352, RUPX_COIN_TYPE, 0, 1, 0},
                          mining[5] = {352, RUPX_COIN_TYPE, 0, 2, 0}, arrange[5] = {352, RUPX_COIN_TYPE, 0, 3, 0};
    char phrase[512];
    uint8_t seed[64];
    int err;
    memcpy(k->entropy, entropy, 32);
    if ((err = rupx_keys_mnemonic(entropy, phrase, sizeof phrase))) return err;
    mnemonic_to_seed(phrase, "", seed, NULL); /* BIP39 seed, empty passphrase in v1 */
    memzero(phrase, sizeof phrase);
    err = derive(seed, spend, 5, k->spend);
    if (!err) err = derive(seed, scan, 5, k->scan);
    if (!err) err = derive(seed, mining, 5, k->mining);
    if (!err) err = derive(seed, arrange, 5, k->arrange);
    memcpy(k->seed, seed, 64);
    memzero(seed, sizeof seed);
    if (!err) err = rupx_sp_pubkey(k->spend, k->B_spend);
    if (!err) err = rupx_sp_pubkey(k->scan, k->B_scan);
    if (!err) err = rupx_sp_xonly(k->mining, k->mining_x);
    if (!err) err = rupx_sp_xonly(k->arrange, k->arrange_x);
    return err;
}

int rupx_keys_from_mnemonic(const char *mnemonic, rupx_wallet_keys *k) {
    uint8_t bits[33];
    size_t words = 1;
    const char *p;
    int err;
    for (p = mnemonic; *p; p++) words += *p == ' ';
    if (words != 24 || !mnemonic_check(mnemonic) || mnemonic_to_bits(mnemonic, bits) != 264) return RUPX_ERR_BAD_MNEMONIC;
    err = rupx_keys_from_entropy(bits, k);
    memzero(bits, sizeof bits);
    return err;
}

void rupx_keys_wipe(rupx_wallet_keys *k) {
    memzero(k, sizeof *k);
}

int rupx_address_encode(rupx_net net, const uint8_t B_scan[33], const uint8_t B_spend[33], char *out, size_t cap) {
    uint8_t payload[67];
    payload[0] = 0x00; /* version 0 */
    memcpy(payload + 1, B_scan, 33);
    memcpy(payload + 34, B_spend, 33);
    return rupx_bech32m_encode(HRP[net], payload, sizeof payload, out, cap);
}

int rupx_address_decode(rupx_net net, const char *addr, uint8_t B_scan[33], uint8_t B_spend[33]) {
    char hrp[16];
    uint8_t payload[80];
    size_t len;
    if (rupx_bech32m_decode(addr, RUPX_BECH32M_MAX_LEN, hrp, sizeof hrp, payload, sizeof payload, &len) ||
        strcmp(hrp, HRP[net]) != 0 || len != 67 || payload[0] != 0x00)
        return RUPX_ERR_BAD_ADDRESS;
    memcpy(B_scan, payload + 1, 33);
    memcpy(B_spend, payload + 34, 33);
    {
        secp256k1_pubkey p; /* both must be real curve points */
        if (!secp256k1_ec_pubkey_parse(ctx(), &p, B_scan, 33) || !secp256k1_ec_pubkey_parse(ctx(), &p, B_spend, 33))
            return RUPX_ERR_BAD_ADDRESS;
    }
    return RUPX_OK;
}

static int encode_v(rupx_net net, uint8_t version, const uint8_t d[32], char *out, size_t cap) {
    uint8_t payload[33];
    payload[0] = version;
    memcpy(payload + 1, d, 32);
    return rupx_bech32m_encode(HRP[net], payload, sizeof payload, out, cap);
}

int rupx_keyaddr_encode(rupx_net net, const uint8_t x[32], char *out, size_t cap) {
    return encode_v(net, 1, x, out, cap);
}

int rupx_scriptaddr_encode(rupx_net net, const uint8_t script_hash[32], char *out, size_t cap) {
    return encode_v(net, 2, script_hash, out, cap);
}

int rupx_pqaddr_encode(rupx_net net, const uint8_t pk[32], char *out, size_t cap) {
    return encode_v(net, 3, pk, out, cap);
}

uint8_t rupx_dest_output_type(int kind) {
    return kind == RUPX_DEST_KEY ? RUPX_PAY_KEY : kind == RUPX_DEST_PQ ? RUPX_PAY_PQ : RUPX_PAY_SCRIPT;
}

int rupx_dest_decode(rupx_net net, const char *addr, rupx_dest *d) {
    char hrp[16];
    uint8_t payload[80];
    size_t len;
    memset(d, 0, sizeof *d);
    if (rupx_address_decode(net, addr, d->B_scan, d->B_spend) == RUPX_OK) return RUPX_OK; /* version 0 */
    if (rupx_bech32m_decode(addr, RUPX_BECH32M_MAX_LEN, hrp, sizeof hrp, payload, sizeof payload, &len) ||
        strcmp(hrp, HRP[net]) != 0 || len != 33 || (payload[0] < 1 || payload[0] > 3))
        return RUPX_ERR_BAD_ADDRESS;
    d->kind = payload[0];
    memcpy(d->payload, payload + 1, 32);
    if (d->kind == RUPX_DEST_KEY) {
        secp256k1_xonly_pubkey p; /* must be a real key, or the coins are lost */
        if (!secp256k1_xonly_pubkey_parse(ctx(), &p, d->payload)) return RUPX_ERR_BAD_ADDRESS;
    }
    return RUPX_OK;
}

/* m/352'/7865'/0'/<branch>'/i', x-only */
static int branch_key(const rupx_wallet_keys *k, uint32_t branch, uint32_t i, uint8_t sk[32], uint8_t x[32]) {
    uint32_t path[5] = {352, RUPX_COIN_TYPE, 0, 0, 0};
    int err;
    if (i >= 0x80000000u) return RUPX_ERR_RANGE; /* hardened indices only */
    path[3] = branch;
    path[4] = i;
    if ((err = derive(k->seed, path, 5, sk)) || (err = rupx_sp_xonly(sk, x))) memzero(sk, 32);
    return err;
}

int rupx_keys_swap(const rupx_wallet_keys *k, uint32_t i, uint8_t sk[32], uint8_t x[32]) { return branch_key(k, 4, i, sk, x); }

int rupx_keys_deposit(const rupx_wallet_keys *k, uint32_t i, uint8_t sk[32], uint8_t x[32]) { return branch_key(k, 5, i, sk, x); }

int rupx_keys_pq(const rupx_wallet_keys *k, uint32_t i, uint8_t pk[32], uint8_t sk[64]) {
    uint8_t msg[68], h[64];
    memcpy(msg, k->seed, 64);
    msg[64] = (uint8_t)i;
    msg[65] = (uint8_t)(i >> 8);
    msg[66] = (uint8_t)(i >> 16);
    msg[67] = (uint8_t)(i >> 24);
    rupx_tagged_hash("RUPX/pq-key", msg, sizeof msg, h);
    rupx_tagged_hash("RUPX/pq-key2", msg, sizeof msg, h + 32);
    rupx_slhdsa_keygen(h, pk, sk); /* first 48 bytes */
    memzero(msg, sizeof msg);
    memzero(h, sizeof h);
    return RUPX_OK;
}
