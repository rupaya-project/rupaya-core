/* SPEC.md §1.5: SLH-DSA-SHA2-128s, clean-room from FIPS 205 (Algorithms 1-24 and §11.2.1).
 * No heap, no I/O. Hash calls share one precomputed SHA-256 state of PK.seed || 0^48. */
#include "rupx/slhdsa.h"

#include <string.h>

#include "rupx/error.h"
#include "rupx/hash.h"

#define N 16
#define HP 9
#define D 7
#define A 12
#define K 14
#define W 16
#define LEN1 32
#define LEN 35
#define FORS_SIG (K * (A + 1) * N) /* 2912 */
#define XMSS_SIG ((LEN + HP) * N)  /* 704 */

enum { WOTS_HASH, WOTS_PK, TREE, FORS_TREE, FORS_ROOTS, WOTS_PRF, FORS_PRF };

typedef uint8_t adrs[32];
typedef struct {
    rupx_sha256_ctx seeded; /* after PK.seed || 0^(64-n): exactly one block */
    const uint8_t *sk_seed; /* NULL when only verifying */
} slh_ctx;

static void put32(uint8_t *p, uint32_t v) {
    p[0] = (uint8_t)(v >> 24); p[1] = (uint8_t)(v >> 16); p[2] = (uint8_t)(v >> 8); p[3] = (uint8_t)v;
}
static uint32_t get32(const uint8_t *p) {
    return (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 8 | p[3];
}
static void set_layer(adrs a, uint32_t v) { put32(a, v); }
static void set_tree(adrs a, uint64_t t) { memset(a + 4, 0, 4); put32(a + 8, (uint32_t)(t >> 32)); put32(a + 12, (uint32_t)t); }
static void set_type(adrs a, uint32_t t) { put32(a + 16, t); memset(a + 20, 0, 12); }
static void set_keypair(adrs a, uint32_t v) { put32(a + 20, v); }
static uint32_t get_keypair(const adrs a) { return get32(a + 20); }
static void set_chain(adrs a, uint32_t v) { put32(a + 24, v); } /* also tree height */
static void set_hash(adrs a, uint32_t v) { put32(a + 28, v); }  /* also tree index */
static uint32_t get_index(const adrs a) { return get32(a + 28); }

static void ctx_init(slh_ctx *c, const uint8_t pk_seed[N], const uint8_t *sk_seed) {
    static const uint8_t zeros[64 - N] = {0};
    rupx_sha256_init(&c->seeded);
    rupx_sha256_write(&c->seeded, pk_seed, N);
    rupx_sha256_write(&c->seeded, zeros, sizeof zeros);
    c->sk_seed = sk_seed;
}

/* F, H, T_l and PRF (category 1): Trunc_n(SHA-256(PK.seed || 0^48 || ADRSc || in)). in may alias out. */
static void th(const slh_ctx *c, const adrs a, const uint8_t *in, size_t len, uint8_t out[N]) {
    rupx_sha256_ctx h = c->seeded;
    uint8_t ac[22], d[32];
    ac[0] = a[3];
    memcpy(ac + 1, a + 8, 8);
    ac[9] = a[19];
    memcpy(ac + 10, a + 20, 12);
    rupx_sha256_write(&h, ac, sizeof ac);
    rupx_sha256_write(&h, in, len);
    rupx_sha256_final(&h, d);
    memcpy(out, d, N);
}

static void base_2b(const uint8_t *x, unsigned b, unsigned out_len, uint32_t *out) {
    unsigned in = 0, bits = 0, i;
    uint32_t total = 0;
    for (i = 0; i < out_len; i++) {
        while (bits < b) { total = (total << 8) | x[in++]; bits += 8; }
        bits -= b;
        out[i] = (total >> bits) & ((1u << b) - 1);
    }
}

static void chain(const slh_ctx *c, uint8_t x[N], uint32_t i, uint32_t s, adrs a) {
    uint32_t j;
    for (j = i; j < i + s; j++) { set_hash(a, j); th(c, a, x, N, x); }
}

static void wots_digits(const uint8_t m[N], uint32_t msg[LEN]) {
    uint32_t csum = 0;
    uint8_t cb[2];
    unsigned i;
    base_2b(m, 4, LEN1, msg);
    for (i = 0; i < LEN1; i++) csum += W - 1 - msg[i];
    csum <<= 4; /* (8 - (len2 * lg_w mod 8)) mod 8 */
    cb[0] = (uint8_t)(csum >> 8);
    cb[1] = (uint8_t)csum;
    base_2b(cb, 4, LEN - LEN1, msg + LEN1);
}

static void wots_sk(const slh_ctx *c, const adrs a, uint32_t i, uint8_t out[N]) {
    adrs s;
    memcpy(s, a, 32);
    set_type(s, WOTS_PRF);
    set_keypair(s, get_keypair(a));
    set_chain(s, i);
    th(c, s, c->sk_seed, N, out);
}

static void wots_pk(const slh_ctx *c, const adrs a, const uint8_t tmp[LEN * N], uint8_t pk[N]) {
    adrs p;
    memcpy(p, a, 32);
    set_type(p, WOTS_PK);
    set_keypair(p, get_keypair(a));
    th(c, p, tmp, LEN * N, pk);
}

static void wots_pkgen(const slh_ctx *c, adrs a, uint8_t pk[N]) {
    uint8_t tmp[LEN * N];
    unsigned i;
    for (i = 0; i < LEN; i++) {
        wots_sk(c, a, i, tmp + i * N);
        set_chain(a, i);
        chain(c, tmp + i * N, 0, W - 1, a);
    }
    wots_pk(c, a, tmp, pk);
}

static void wots_sign(const slh_ctx *c, const uint8_t m[N], adrs a, uint8_t *sig) {
    uint32_t msg[LEN];
    unsigned i;
    wots_digits(m, msg);
    for (i = 0; i < LEN; i++) {
        wots_sk(c, a, i, sig + i * N);
        set_chain(a, i);
        chain(c, sig + i * N, 0, msg[i], a);
    }
}

/* m may alias pk: the digits are taken before pk is written. */
static void wots_pk_from_sig(const slh_ctx *c, const uint8_t *sig, const uint8_t m[N], adrs a, uint8_t pk[N]) {
    uint32_t msg[LEN];
    uint8_t tmp[LEN * N];
    unsigned i;
    wots_digits(m, msg);
    memcpy(tmp, sig, sizeof tmp);
    for (i = 0; i < LEN; i++) {
        set_chain(a, i);
        chain(c, tmp + i * N, msg[i], W - 1 - msg[i], a);
    }
    wots_pk(c, a, tmp, pk);
}

static void xmss_node(const slh_ctx *c, uint32_t i, uint32_t z, adrs a, uint8_t out[N]) {
    uint8_t lr[2 * N];
    if (z == 0) {
        set_type(a, WOTS_HASH);
        set_keypair(a, i);
        wots_pkgen(c, a, out);
        return;
    }
    xmss_node(c, 2 * i, z - 1, a, lr);
    xmss_node(c, 2 * i + 1, z - 1, a, lr + N);
    set_type(a, TREE);
    set_chain(a, z);
    set_hash(a, i);
    th(c, a, lr, 2 * N, out);
}

static void xmss_sign(const slh_ctx *c, const uint8_t m[N], uint32_t idx, adrs a, uint8_t *sig) {
    unsigned j;
    for (j = 0; j < HP; j++) xmss_node(c, (idx >> j) ^ 1u, j, a, sig + LEN * N + j * N);
    set_type(a, WOTS_HASH);
    set_keypair(a, idx);
    wots_sign(c, m, a, sig);
}

/* Climb from a leaf to the root; used by XMSS (h' levels) and FORS (a levels). */
static void climb(const slh_ctx *c, uint8_t node[N], uint32_t leaf_bits, const uint8_t *auth, unsigned levels, adrs a) {
    uint8_t buf[2 * N];
    unsigned k;
    for (k = 0; k < levels; k++) {
        set_chain(a, k + 1);
        if (((leaf_bits >> k) & 1) == 0) {
            set_hash(a, get_index(a) / 2);
            memcpy(buf, node, N);
            memcpy(buf + N, auth + k * N, N);
        } else {
            set_hash(a, (get_index(a) - 1) / 2);
            memcpy(buf, auth + k * N, N);
            memcpy(buf + N, node, N);
        }
        th(c, a, buf, 2 * N, node);
    }
}

static void xmss_pk_from_sig(const slh_ctx *c, uint32_t idx, const uint8_t *sig, const uint8_t m[N], adrs a,
                             uint8_t root[N]) {
    set_type(a, WOTS_HASH);
    set_keypair(a, idx);
    wots_pk_from_sig(c, sig, m, a, root);
    set_type(a, TREE);
    set_hash(a, idx);
    climb(c, root, idx, sig + LEN * N, HP, a);
}

static void ht_sign(const slh_ctx *c, const uint8_t m[N], uint64_t tree, uint32_t leaf, uint8_t *sig) {
    adrs a;
    uint8_t root[N];
    unsigned j;
    memset(a, 0, sizeof a);
    set_tree(a, tree);
    xmss_sign(c, m, leaf, a, sig);
    xmss_pk_from_sig(c, leaf, sig, m, a, root);
    for (j = 1; j < D; j++) {
        leaf = (uint32_t)(tree & ((1u << HP) - 1));
        tree >>= HP;
        set_layer(a, j);
        set_tree(a, tree);
        xmss_sign(c, root, leaf, a, sig + j * XMSS_SIG);
        if (j < D - 1) xmss_pk_from_sig(c, leaf, sig + j * XMSS_SIG, root, a, root);
    }
}

static int ht_verify(const slh_ctx *c, const uint8_t m[N], const uint8_t *sig, uint64_t tree, uint32_t leaf,
                     const uint8_t pk_root[N]) {
    adrs a;
    uint8_t node[N];
    unsigned j;
    memset(a, 0, sizeof a);
    set_tree(a, tree);
    xmss_pk_from_sig(c, leaf, sig, m, a, node);
    for (j = 1; j < D; j++) {
        leaf = (uint32_t)(tree & ((1u << HP) - 1));
        tree >>= HP;
        set_layer(a, j);
        set_tree(a, tree);
        xmss_pk_from_sig(c, leaf, sig + j * XMSS_SIG, node, a, node);
    }
    return memcmp(node, pk_root, N) == 0;
}

static void fors_sk(const slh_ctx *c, const adrs a, uint32_t idx, uint8_t out[N]) {
    adrs s;
    memcpy(s, a, 32);
    set_type(s, FORS_PRF);
    set_keypair(s, get_keypair(a));
    set_hash(s, idx);
    th(c, s, c->sk_seed, N, out);
}

static void fors_node(const slh_ctx *c, uint32_t i, uint32_t z, adrs a, uint8_t out[N]) {
    uint8_t lr[2 * N];
    if (z == 0) {
        fors_sk(c, a, i, lr);
        set_chain(a, 0);
        set_hash(a, i);
        th(c, a, lr, N, out);
        return;
    }
    fors_node(c, 2 * i, z - 1, a, lr);
    fors_node(c, 2 * i + 1, z - 1, a, lr + N);
    set_chain(a, z);
    set_hash(a, i);
    th(c, a, lr, 2 * N, out);
}

static void fors_sign(const slh_ctx *c, const uint8_t md[21], adrs a, uint8_t *sig) {
    uint32_t idx[K];
    unsigned i, j;
    base_2b(md, A, K, idx);
    for (i = 0; i < K; i++) {
        uint8_t *s = sig + i * (A + 1) * N;
        fors_sk(c, a, (i << A) + idx[i], s);
        for (j = 0; j < A; j++) fors_node(c, (i << (A - j)) + ((idx[i] >> j) ^ 1u), j, a, s + N + j * N);
    }
}

static void fors_pk_from_sig(const slh_ctx *c, const uint8_t *sig, const uint8_t md[21], adrs a, uint8_t pk[N]) {
    uint32_t idx[K];
    uint8_t roots[K * N];
    adrs p;
    unsigned i;
    base_2b(md, A, K, idx);
    for (i = 0; i < K; i++) {
        const uint8_t *s = sig + i * (A + 1) * N;
        set_chain(a, 0);
        set_hash(a, (i << A) + idx[i]);
        th(c, a, s, N, roots + i * N);
        climb(c, roots + i * N, idx[i], s + N, A, a);
    }
    memcpy(p, a, 32);
    set_type(p, FORS_ROOTS);
    set_keypair(p, get_keypair(a));
    th(c, p, roots, sizeof roots, pk);
}

static const uint8_t PREFIX[2] = {0, 0}; /* pure mode, empty context: M' = 0x00 || 0x00 || M */

/* H_msg = MGF1-SHA-256(R || PK.seed || SHA-256(R || PK.seed || PK.root || M'), 30): one block. */
static void h_msg(const uint8_t R[N], const uint8_t pk[32], const uint8_t *m, size_t len, uint8_t dg[30]) {
    static const uint8_t ctr[4] = {0, 0, 0, 0};
    rupx_sha256_ctx h;
    uint8_t inner[32], out[32];
    rupx_sha256_init(&h);
    rupx_sha256_write(&h, R, N);
    rupx_sha256_write(&h, pk, 32);
    rupx_sha256_write(&h, PREFIX, 2);
    rupx_sha256_write(&h, m, len);
    rupx_sha256_final(&h, inner);
    rupx_sha256_init(&h);
    rupx_sha256_write(&h, R, N);
    rupx_sha256_write(&h, pk, N);
    rupx_sha256_write(&h, inner, 32);
    rupx_sha256_write(&h, ctr, 4);
    rupx_sha256_final(&h, out);
    memcpy(dg, out, 30);
}

/* PRF_msg = Trunc_n(HMAC-SHA-256(SK.prf, opt_rand || M')). */
static void prf_msg(const uint8_t sk_prf[N], const uint8_t opt[N], const uint8_t *m, size_t len, uint8_t R[N]) {
    rupx_sha256_ctx h;
    uint8_t k[64], d[32];
    unsigned i;
    memset(k, 0x36, sizeof k);
    for (i = 0; i < N; i++) k[i] ^= sk_prf[i];
    rupx_sha256_init(&h);
    rupx_sha256_write(&h, k, sizeof k);
    rupx_sha256_write(&h, opt, N);
    rupx_sha256_write(&h, PREFIX, 2);
    rupx_sha256_write(&h, m, len);
    rupx_sha256_final(&h, d);
    memset(k, 0x5c, sizeof k);
    for (i = 0; i < N; i++) k[i] ^= sk_prf[i];
    rupx_sha256_init(&h);
    rupx_sha256_write(&h, k, sizeof k);
    rupx_sha256_write(&h, d, 32);
    rupx_sha256_final(&h, d);
    memcpy(R, d, N);
}

static void split(const uint8_t dg[30], uint64_t *tree, uint32_t *leaf) {
    uint64_t t = 0;
    unsigned i;
    for (i = 21; i < 28; i++) t = (t << 8) | dg[i];
    *tree = t & ((1ull << 54) - 1);
    *leaf = (((uint32_t)dg[28] << 8) | dg[29]) & ((1u << HP) - 1);
}

void rupx_slhdsa_keygen(const uint8_t seed[48], uint8_t pk[32], uint8_t sk[64]) {
    slh_ctx c;
    adrs a;
    memcpy(sk, seed, 48);
    memcpy(pk, seed + 32, N);
    ctx_init(&c, pk, sk);
    memset(a, 0, sizeof a);
    set_layer(a, D - 1);
    xmss_node(&c, 0, HP, a, pk + N);
    memcpy(sk + 48, pk + N, N);
}

void rupx_slhdsa_sign(const uint8_t sk[64], const uint8_t *msg, size_t len, uint8_t sig[RUPX_SLHDSA_SIG_LEN]) {
    slh_ctx c;
    adrs a;
    uint8_t dg[30], pk_fors[N];
    uint64_t tree;
    uint32_t leaf;
    ctx_init(&c, sk + 32, sk);
    prf_msg(sk + N, sk + 32, msg, len, sig); /* deterministic: opt_rand = PK.seed */
    h_msg(sig, sk + 32, msg, len, dg);
    split(dg, &tree, &leaf);
    memset(a, 0, sizeof a);
    set_tree(a, tree);
    set_type(a, FORS_TREE);
    set_keypair(a, leaf);
    fors_sign(&c, dg, a, sig + N);
    fors_pk_from_sig(&c, sig + N, dg, a, pk_fors);
    ht_sign(&c, pk_fors, tree, leaf, sig + N + FORS_SIG);
}

int rupx_slhdsa_verify(const uint8_t pk[32], const uint8_t *msg, size_t len, const uint8_t sig[RUPX_SLHDSA_SIG_LEN]) {
    slh_ctx c;
    adrs a;
    uint8_t dg[30], pk_fors[N];
    uint64_t tree;
    uint32_t leaf;
    ctx_init(&c, pk, NULL);
    h_msg(sig, pk, msg, len, dg);
    split(dg, &tree, &leaf);
    memset(a, 0, sizeof a);
    set_tree(a, tree);
    set_type(a, FORS_TREE);
    set_keypair(a, leaf);
    fors_pk_from_sig(&c, sig + N, dg, a, pk_fors);
    return ht_verify(&c, pk_fors, sig + N + FORS_SIG, tree, leaf, pk + N) ? RUPX_OK : RUPX_ERR_INVALID_SIG;
}
