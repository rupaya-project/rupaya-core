/* Encrypted wallet file. Layout (all of the header is authenticated as associated data):
 *   "RPXWLT01" | u8 net | salt[16] | u32 iterations | nonce[12] | u32 ct_len | ct | tag[16]
 * key = PBKDF2-HMAC-SHA512(passphrase, salt, iterations)[0..32); AEAD = ChaCha20-Poly1305 (RFC 7539).
 * Fresh salt and nonce on every save; the file is replaced atomically (write, fsync, rename). */
#define _POSIX_C_SOURCE 200809L
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "memzero.h"
#include "pbkdf2.h"
#include "rfc7539.h"
#include "rupx/encoding.h"
#include "rupx/error.h"
#include "rupx/tx.h"
#include "wallet.h"

#define HDR_LEN (8 + 1 + 16 + 4 + 12 + 4)

/* trezor's rfc7539_init reads key and nonce as 32-bit words, so pass 4-byte-aligned copies. */
static void aead_init(chacha20poly1305_ctx *aead, const uint8_t key[32], const uint8_t *nonce) {
    uint32_t k32[8], n32[3];
    memcpy(k32, key, 32);
    memcpy(n32, nonce, 12);
    rfc7539_init(aead, (const uint8_t *)k32, (const uint8_t *)n32);
    memzero(k32, sizeof k32);
}
static const char MAGIC[8] = {'R', 'P', 'X', 'W', 'L', 'T', '0', '1'};
/* A different magic, so an older rupx-cli refuses a watch-only file instead of reading its empty
 * seed field as a real (all-zero, publicly known) wallet. */
static const char MAGIC_WATCH[8] = {'R', 'P', 'X', 'W', 'A', 'T', '0', '1'};

int rupx_wallet_init(rupx_wallet *w, rupx_net net, const uint8_t entropy[32], uint32_t birth_height) {
    memset(w, 0, sizeof *w);
    w->net = net;
    w->birth_height = birth_height;
    w->scan_height = birth_height ? birth_height - 1 : 0;
    return rupx_keys_from_entropy(entropy, &w->keys);
}

void rupx_wallet_free(rupx_wallet *w) {
    size_t i;
    for (i = 0; i < w->n_arr; i++) free(w->arr[i].script);
    free(w->arr);
    for (i = 0; i < w->n_hist; i++) free(w->hist[i].raw);
    free(w->hist);
    free(w->coins);
    free(w->pq_pk);
    free(w->swap_x);
    free(w->deposit_x);
    free(w->deposit_sorted);
    rupx_keys_wipe(&w->keys);
    memset(w, 0, sizeof *w);
}

static void *grow(void *arr, size_t *cap, size_t elem) {
    size_t ncap = *cap ? *cap * 2 : 16;
    void *n = realloc(arr, ncap * elem);
    if (n) *cap = ncap;
    return n;
}

rupx_wcoin *rupx_wallet_add_coin(rupx_wallet *w) {
    if (w->n_coins == w->cap_coins) {
        rupx_wcoin *n = grow(w->coins, &w->cap_coins, sizeof *n);
        if (!n) return NULL;
        w->coins = n;
    }
    memset(&w->coins[w->n_coins], 0, sizeof w->coins[0]);
    return &w->coins[w->n_coins++];
}

rupx_whist *rupx_wallet_add_hist(rupx_wallet *w) {
    if (w->n_hist == w->cap_hist) {
        rupx_whist *n = grow(w->hist, &w->cap_hist, sizeof *n);
        if (!n) return NULL;
        w->hist = n;
    }
    memset(&w->hist[w->n_hist], 0, sizeof w->hist[0]);
    return &w->hist[w->n_hist++];
}

rupx_whist *rupx_wallet_find_hist(rupx_wallet *w, const uint8_t txid[32]) {
    size_t i;
    for (i = 0; i < w->n_hist; i++)
        if (memcmp(w->hist[i].txid, txid, 32) == 0) return &w->hist[i];
    return NULL;
}

rupx_wcoin *rupx_wallet_find_coin(rupx_wallet *w, const uint8_t txid[32], uint32_t index) {
    size_t i;
    for (i = 0; i < w->n_coins; i++)
        if (w->coins[i].index == index && memcmp(w->coins[i].txid, txid, 32) == 0) return &w->coins[i];
    return NULL;
}

rupx_warr *rupx_wallet_find_arr(rupx_wallet *w, const uint8_t id[32]) {
    size_t i;
    for (i = 0; i < w->n_arr; i++)
        if (memcmp(w->arr[i].id, id, 32) == 0) return &w->arr[i];
    return NULL;
}

rupx_warr *rupx_wallet_add_arr(rupx_wallet *w, const uint8_t *script, size_t len) {
    uint8_t id[32];
    rupx_warr *a;
    rupx_script_hash(script, len, id);
    if ((a = rupx_wallet_find_arr(w, id))) return a;
    if (w->n_arr == w->cap_arr) {
        rupx_warr *n = grow(w->arr, &w->cap_arr, sizeof *n);
        if (!n) return NULL;
        w->arr = n;
    }
    a = &w->arr[w->n_arr];
    memset(a, 0, sizeof *a);
    if (!(a->script = malloc(len ? len : 1))) return NULL;
    memcpy(a->script, script, len);
    a->script_len = len;
    memcpy(a->id, id, 32);
    w->n_arr++;
    return a;
}

int rupx_wallet_pq_extend(rupx_wallet *w, uint32_t n) {
    uint8_t sk[64];
    if (w->watch_only) return n > w->n_pq ? RUPX_ERR_RANGE : RUPX_OK; /* no seed to derive from */
    if (n > w->n_pq) {
        uint8_t(*p)[32] = realloc(w->pq_pk, (size_t)n * 32);
        if (!p) return RUPX_ERR_IO;
        w->pq_pk = p;
    }
    while (w->n_pq < n) {
        int err = rupx_keys_pq(&w->keys, w->n_pq, w->pq_pk[w->n_pq], sk);
        memzero(sk, sizeof sk);
        if (err) return err;
        w->n_pq++;
    }
    return RUPX_OK;
}

int rupx_wallet_pq_find(const rupx_wallet *w, const uint8_t pk[32], uint32_t *i) {
    uint32_t k;
    for (k = 0; k < w->n_pq; k++)
        if (memcmp(w->pq_pk[k], pk, 32) == 0) {
            *i = k;
            return 1;
        }
    return 0;
}

static int swap_extend(rupx_wallet *w, uint32_t n) {
    uint8_t sk[32];
    if (w->watch_only) return RUPX_ERR_RANGE; /* no seed */
    if (n <= w->n_swap) return RUPX_OK;
    {
        uint8_t(*p)[32] = realloc(w->swap_x, (size_t)n * 32);
        if (!p) return RUPX_ERR_IO;
        w->swap_x = p;
    }
    while (w->n_swap < n) {
        int err = rupx_keys_swap(&w->keys, w->n_swap, sk, w->swap_x[w->n_swap]);
        memzero(sk, sizeof sk);
        if (err) return err;
        w->n_swap++;
    }
    return RUPX_OK;
}

int rupx_wallet_swap_issue(rupx_wallet *w, uint32_t *i, uint8_t x[32]) {
    int err;
    if (w->swap_next >= 0x7fffffffu - RUPX_SWAP_GAP) return RUPX_ERR_RANGE;
    if ((err = swap_extend(w, w->swap_next + 1))) return err;
    *i = w->swap_next++;
    memcpy(x, w->swap_x[*i], 32);
    return RUPX_OK;
}

int rupx_wallet_swap_find(rupx_wallet *w, const uint8_t x[32], uint32_t *i) {
    uint32_t k;
    if (w->watch_only || w->swap_next >= 0x7fffffffu - RUPX_SWAP_GAP ||
        swap_extend(w, w->swap_next + RUPX_SWAP_GAP))
        return 0;
    for (k = 0; k < w->swap_next + RUPX_SWAP_GAP; k++)
        if (memcmp(w->swap_x[k], x, 32) == 0) {
            if (k >= w->swap_next) w->swap_next = k + 1;
            *i = k;
            return 1;
        }
    return 0;
}

int rupx_wallet_swap_secret(const rupx_wallet *w, uint32_t i, uint8_t sk[32]) {
    uint8_t x[32];
    if (w->watch_only) return RUPX_ERR_BAD_CONFIG;
    return rupx_keys_swap(&w->keys, i, sk, x);
}

static const rupx_wallet *deposit_cmp_w;
static int deposit_cmp(const void *a, const void *b) {
    return memcmp(deposit_cmp_w->deposit_x[*(const uint32_t *)a], deposit_cmp_w->deposit_x[*(const uint32_t *)b], 32);
}

/* Derive deposit keys until n_deposit >= n and keep deposit_sorted ordered by key. */
static int deposit_extend(rupx_wallet *w, uint32_t n) {
    uint8_t sk[32];
    uint32_t k;
    if (w->watch_only || n > RUPX_DEPOSIT_MAX) return RUPX_ERR_RANGE;
    if (n <= w->n_deposit) return RUPX_OK;
    {
        uint8_t(*p)[32] = realloc(w->deposit_x, (size_t)n * 32);
        uint32_t *s;
        if (!p) return RUPX_ERR_IO;
        w->deposit_x = p;
        if (!(s = realloc(w->deposit_sorted, (size_t)n * sizeof *s))) return RUPX_ERR_IO;
        w->deposit_sorted = s;
    }
    for (k = w->n_deposit; k < n; k++) {
        int err = rupx_keys_deposit(&w->keys, k, sk, w->deposit_x[k]);
        memzero(sk, sizeof sk);
        if (err) return err;
        w->deposit_sorted[k] = k;
    }
    w->n_deposit = n;
    deposit_cmp_w = w; /* shortcut: re-sorts everything on growth; fine while windows are thousands of keys */
    qsort(w->deposit_sorted, n, sizeof *w->deposit_sorted, deposit_cmp);
    return RUPX_OK;
}

static uint32_t deposit_window(const rupx_wallet *w) {
    uint32_t want = w->deposit_used + RUPX_DEPOSIT_LOOKAHEAD;
    if (want < w->deposit_next) want = w->deposit_next;
    return want > RUPX_DEPOSIT_MAX ? RUPX_DEPOSIT_MAX : want;
}

int rupx_wallet_deposit_key(rupx_wallet *w, uint32_t i, uint8_t x[32]) {
    int err;
    if (i >= RUPX_DEPOSIT_MAX) return RUPX_ERR_RANGE;
    if ((err = deposit_extend(w, i + 1))) return err;
    memcpy(x, w->deposit_x[i], 32);
    return RUPX_OK;
}

int rupx_wallet_deposit_issue(rupx_wallet *w, uint32_t *i, uint8_t x[32], int *beyond) {
    int err;
    if (w->deposit_next >= RUPX_DEPOSIT_MAX - 1) return RUPX_ERR_RANGE;
    if ((err = rupx_wallet_deposit_key(w, w->deposit_next, x))) return err;
    *i = w->deposit_next++;
    *beyond = *i >= w->deposit_used + RUPX_DEPOSIT_LOOKAHEAD; /* a restore finds it only if told to look this far */
    return RUPX_OK;
}

int rupx_wallet_deposit_find(rupx_wallet *w, const uint8_t x[32], uint32_t *i) {
    uint32_t lo = 0, hi;
    if (w->watch_only || deposit_extend(w, deposit_window(w))) return 0;
    hi = w->n_deposit;
    while (lo < hi) {
        uint32_t mid = lo + (hi - lo) / 2;
        int c = memcmp(w->deposit_x[w->deposit_sorted[mid]], x, 32);
        if (c == 0) {
            if (w->deposit_sorted[mid] >= deposit_window(w)) return 0; /* derived for display, not watched */
            *i = w->deposit_sorted[mid];
            if (*i >= w->deposit_used) w->deposit_used = *i + 1; /* never lowered, not even by a reorg */
            if (w->deposit_used > w->deposit_next) w->deposit_next = w->deposit_used; /* never hand out a paid key */
            return 1;
        }
        if (c < 0) lo = mid + 1;
        else hi = mid;
    }
    return 0;
}

int rupx_wallet_deposit_secret(const rupx_wallet *w, uint32_t i, uint8_t sk[32]) {
    uint8_t x[32];
    if (w->watch_only) return RUPX_ERR_BAD_CONFIG;
    return rupx_keys_deposit(&w->keys, i, sk, x);
}

uint32_t rupx_wallet_pq_issue_index(const rupx_wallet *w) {
    /* Reusing an unpaid key is safe for funds (SLH-DSA is stateless) and costs only a little privacy. */
    return w->pq_next < w->pq_used + RUPX_PQ_GAP ? w->pq_next : w->pq_used;
}

static int random_bytes(uint8_t *out, size_t n) {
    FILE *f = fopen("/dev/urandom", "rb");
    size_t got = f ? fread(out, 1, n, f) : 0;
    if (f) fclose(f);
    return got == n ? RUPX_OK : RUPX_ERR_IO;
}

static size_t plaintext_size(const rupx_wallet *w) {
    size_t n = 32 + 4 + 4 + 32 + 10 + w->n_coins * (32 + 4 + 8 + 1 + 32 + 32 + 4 + 1 + 1) + 10, i;
    for (i = 0; i < w->n_hist; i++) n += 32 + 1 + 1 + 4 + 8 + 8 + 10 + w->hist[i].raw_len;
    for (i = 0, n += 10; i < w->n_arr; i++) n += 10 + w->arr[i].script_len + 1 + 32;
    n += 4 + 4 + 10 + 32 * (size_t)w->n_pq + 32 + 4 + 8;
    return n;
}

int rupx_wallet_save(const rupx_wallet *w, const char *path, const char *passphrase) {
    size_t cap = plaintext_size(w), i;
    uint8_t *pt = malloc(cap), *ct = malloc(cap), hdr[HDR_LEN], key[64], tag[16];
    char tmp[600];
    rupx_writer pw, hw;
    chacha20poly1305_ctx aead;
    int fd = -1, err = RUPX_ERR_IO;
    if (!pt || !ct) goto done;

    rupx_writer_init(&pw, pt, cap);
    {
        static const uint8_t none[32];
        rupx_write_raw(&pw, w->watch_only ? none : w->keys.entropy, 32); /* watch-only: no seed, ever */
    }
    rupx_write_u32(&pw, w->birth_height);
    rupx_write_u32(&pw, w->scan_height);
    rupx_write_raw(&pw, w->scan_hash, 32);
    rupx_write_varint(&pw, w->n_coins);
    for (i = 0; i < w->n_coins; i++) {
        const rupx_wcoin *c = &w->coins[i];
        rupx_write_raw(&pw, c->txid, 32);
        rupx_write_u32(&pw, c->index);
        rupx_write_u64(&pw, c->amount);
        rupx_write_u8(&pw, c->kind);
        rupx_write_raw(&pw, c->tweak, 32);
        rupx_write_raw(&pw, c->x, 32);
        rupx_write_u32(&pw, c->height);
        rupx_write_u8(&pw, c->is_coinbase);
        rupx_write_u8(&pw, c->state);
    }
    rupx_write_varint(&pw, w->n_hist);
    for (i = 0; i < w->n_hist; i++) {
        const rupx_whist *h = &w->hist[i];
        rupx_write_raw(&pw, h->txid, 32);
        rupx_write_u8(&pw, h->state);
        rupx_write_u8(&pw, h->outgoing);
        rupx_write_u32(&pw, h->height);
        rupx_write_u64(&pw, (uint64_t)h->delta);
        rupx_write_u64(&pw, h->fee);
        rupx_write_bytes(&pw, h->raw ? h->raw : h->txid, h->raw_len);
    }
    /* Arrangements (added in v0.2; files without this section load with none). */
    rupx_write_varint(&pw, w->n_arr);
    for (i = 0; i < w->n_arr; i++) {
        rupx_write_bytes(&pw, w->arr[i].script, w->arr[i].script_len);
        rupx_write_u8(&pw, w->arr[i].has_preimage);
        rupx_write_raw(&pw, w->arr[i].preimage, 32);
    }
    /* Savings keys (added with post-quantum savings; older files load with none). */
    if (w->pq_next || w->n_pq || w->swap_next || w->deposit_next) { /* without savings, swaps or deposits: the v0.2 format */
        rupx_write_u32(&pw, w->pq_next);
        rupx_write_u32(&pw, w->pq_used);
        rupx_write_varint(&pw, w->n_pq);
        for (i = 0; i < w->n_pq; i++) rupx_write_raw(&pw, w->pq_pk[i], 32);
    }
    if (w->watch_only) rupx_write_raw(&pw, w->keys.mining_x, 32); /* the phone's mining public key (zero: none) */
    else if (w->swap_next || w->deposit_next) rupx_write_u32(&pw, w->swap_next); /* §7.2 (added with swap keys; older files: 0) */
    if (!w->watch_only && w->deposit_next) { /* §7.5 (added with deposit keys; older files: 0, 0) */
        rupx_write_u32(&pw, w->deposit_next);
        rupx_write_u32(&pw, w->deposit_used);
    }
    if (pw.err) goto done;

    rupx_writer_init(&hw, hdr, sizeof hdr);
    rupx_write_raw(&hw, (const uint8_t *)(w->watch_only ? MAGIC_WATCH : MAGIC), 8);
    rupx_write_u8(&hw, (uint8_t)w->net);
    if (random_bytes(hdr + 9, 16)) goto done;
    hw.len += 16;
    rupx_write_u32(&hw, RUPX_WALLET_KDF_ITERS);
    if (random_bytes(hdr + hw.len, 12)) goto done;
    hw.len += 12;
    rupx_write_u32(&hw, (uint32_t)pw.len);

    pbkdf2_hmac_sha512((const uint8_t *)passphrase, strlen(passphrase), hdr + 9, 16, RUPX_WALLET_KDF_ITERS, key, 64);
    aead_init(&aead, key, hdr + 29);
    rfc7539_auth(&aead, hdr, HDR_LEN);
    chacha20poly1305_encrypt(&aead, pt, ct, pw.len);
    rfc7539_finish(&aead, HDR_LEN, (int64_t)pw.len, tag);

    snprintf(tmp, sizeof tmp, "%s.tmp", path);
    if ((fd = open(tmp, O_WRONLY | O_CREAT | O_TRUNC, 0600)) < 0) goto done;
    if (write(fd, hdr, HDR_LEN) != HDR_LEN || write(fd, ct, pw.len) != (ssize_t)pw.len || write(fd, tag, 16) != 16 ||
        fsync(fd) != 0)
        goto done;
    close(fd);
    fd = -1;
    if (rename(tmp, path) != 0) goto done;
    err = RUPX_OK;
done:
    if (fd >= 0) close(fd);
    if (pt) memzero(pt, cap);
    memzero(key, sizeof key);
    memzero(&aead, sizeof aead);
    free(pt);
    free(ct);
    return err;
}

static int load(rupx_wallet *w, const char *path, const char *passphrase, int allow_watch) {
    FILE *f = fopen(path, "rb");
    uint8_t hdr[HDR_LEN], key[64], tag[16], want[16], *ct = NULL, *pt = NULL;
    uint32_t iters, ct_len;
    rupx_reader r;
    chacha20poly1305_ctx aead;
    uint64_t n, i;
    uint8_t diff = 0, net, entropy[32];
    int err = RUPX_ERR_IO, watch = 0;
    if (!f) return RUPX_ERR_IO;
    if (fread(hdr, 1, HDR_LEN, f) != HDR_LEN || (memcmp(hdr, MAGIC, 8) != 0 && memcmp(hdr, MAGIC_WATCH, 8) != 0)) goto done;
    if (memcmp(hdr, MAGIC_WATCH, 8) == 0) {
        if (!allow_watch) { err = RUPX_ERR_BAD_CONFIG; goto done; }
        watch = 1;
    }
    rupx_reader_init(&r, hdr + 8, HDR_LEN - 8);
    rupx_read_u8(&r, &net);
    r.pos += 16;
    rupx_read_u32(&r, &iters);
    r.pos += 12;
    rupx_read_u32(&r, &ct_len);
    if (net > 2 || iters == 0 || ct_len > (64u << 20) || !(ct = malloc(ct_len ? ct_len : 1)) || !(pt = malloc(ct_len ? ct_len : 1)))
        goto done;
    if (fread(ct, 1, ct_len, f) != ct_len || fread(tag, 1, 16, f) != 16) goto done;
    pbkdf2_hmac_sha512((const uint8_t *)passphrase, strlen(passphrase), hdr + 9, 16, iters, key, 64);
    aead_init(&aead, key, hdr + 29);
    rfc7539_auth(&aead, hdr, HDR_LEN);
    chacha20poly1305_decrypt(&aead, ct, pt, ct_len);
    rfc7539_finish(&aead, HDR_LEN, ct_len, want);
    for (i = 0; i < 16; i++) diff |= (uint8_t)(tag[i] ^ want[i]); /* constant time */
    if (diff) {
        err = RUPX_ERR_BAD_PASSPHRASE;
        goto done;
    }

    rupx_reader_init(&r, pt, ct_len);
    rupx_read_raw(&r, entropy, 32);
    if (watch) {
        static const uint8_t none[32];
        if (memcmp(entropy, none, 32) != 0) { err = RUPX_ERR_IO; goto done; } /* a watch file never holds a seed */
    }
    if ((err = rupx_wallet_init(w, (rupx_net)net, entropy, 0))) goto done;
    if (watch) {
        rupx_keys_wipe(&w->keys);
        w->watch_only = 1;
    }
    rupx_read_u32(&r, &w->birth_height);
    rupx_read_u32(&r, &w->scan_height);
    rupx_read_raw(&r, w->scan_hash, 32);
    rupx_read_varint(&r, &n);
    for (i = 0; i < n && !r.err; i++) {
        rupx_wcoin *c = rupx_wallet_add_coin(w);
        if (!c) { err = RUPX_ERR_IO; goto done; }
        rupx_read_raw(&r, c->txid, 32);
        rupx_read_u32(&r, &c->index);
        rupx_read_u64(&r, &c->amount);
        rupx_read_u8(&r, &c->kind);
        rupx_read_raw(&r, c->tweak, 32);
        rupx_read_raw(&r, c->x, 32);
        rupx_read_u32(&r, &c->height);
        rupx_read_u8(&r, &c->is_coinbase);
        rupx_read_u8(&r, &c->state);
    }
    rupx_read_varint(&r, &n);
    for (i = 0; i < n && !r.err; i++) {
        rupx_whist *h = rupx_wallet_add_hist(w);
        uint64_t delta;
        const uint8_t *raw;
        size_t raw_len;
        if (!h) { err = RUPX_ERR_IO; goto done; }
        rupx_read_raw(&r, h->txid, 32);
        rupx_read_u8(&r, &h->state);
        rupx_read_u8(&r, &h->outgoing);
        rupx_read_u32(&r, &h->height);
        rupx_read_u64(&r, &delta);
        h->delta = (int64_t)delta;
        rupx_read_u64(&r, &h->fee);
        if (rupx_read_bytes(&r, RUPX_MAX_TX_SIZE_WALLET, &raw, &raw_len) == RUPX_OK && raw_len) {
            if (!(h->raw = malloc(raw_len))) { err = RUPX_ERR_IO; goto done; }
            memcpy(h->raw, raw, raw_len);
            h->raw_len = raw_len;
        }
    }
    if (!r.err && rupx_reader_remaining(&r)) {
        rupx_read_varint(&r, &n);
        for (i = 0; i < n && !r.err; i++) {
            const uint8_t *sc;
            size_t sl;
            rupx_warr *a;
            if (rupx_read_bytes(&r, 10000, &sc, &sl) || !(a = rupx_wallet_add_arr(w, sc, sl))) { err = RUPX_ERR_IO; goto done; }
            rupx_read_u8(&r, &a->has_preimage);
            rupx_read_raw(&r, a->preimage, 32);
        }
    }
    if (!r.err && rupx_reader_remaining(&r)) {
        rupx_read_u32(&r, &w->pq_next);
        rupx_read_u32(&r, &w->pq_used);
        rupx_read_varint(&r, &n);
        if (n > (1u << 20) || !(w->pq_pk = malloc(n ? (size_t)n * 32 : 1))) { err = RUPX_ERR_IO; goto done; }
        for (i = 0; i < n; i++) {
            if (rupx_read_raw(&r, w->pq_pk[i], 32)) break;
            w->n_pq++;
        }
        if (!r.err && (w->pq_used > w->pq_next || w->pq_next > w->n_pq)) { err = RUPX_ERR_IO; goto done; } /* corrupt */
    }
    if (watch && !r.err && rupx_reader_remaining(&r)) rupx_read_raw(&r, w->keys.mining_x, 32);
    if (!watch && !r.err && rupx_reader_remaining(&r)) {
        rupx_read_u32(&r, &w->swap_next);
        if (!r.err && w->swap_next >= 0x7fffffffu - RUPX_SWAP_GAP) { err = RUPX_ERR_IO; goto done; } /* corrupt */
    }
    if (!watch && !r.err && rupx_reader_remaining(&r)) {
        rupx_read_u32(&r, &w->deposit_next);
        rupx_read_u32(&r, &w->deposit_used);
        if (!r.err && (w->deposit_used > w->deposit_next || w->deposit_next >= RUPX_DEPOSIT_MAX)) { err = RUPX_ERR_IO; goto done; } /* corrupt */
    }
    err = r.err ? RUPX_ERR_IO : RUPX_OK;
done:
    if (f) fclose(f);
    if (pt) memzero(pt, ct_len);
    memzero(key, sizeof key);
    memzero(entropy, sizeof entropy);
    free(pt);
    free(ct);
    return err;
}

int rupx_wallet_load(rupx_wallet *w, const char *path, const char *passphrase) { return load(w, path, passphrase, 0); }

int rupx_wallet_load_watch(rupx_wallet *w, const char *path, const char *passphrase) { return load(w, path, passphrase, 1); }

const char *rupx_pay_state_name(uint8_t state) {
    static const char *const names[] = {"SIGNED_OFFLINE", "SEEN_BY_NETWORK", "CONFIRMED", "FAILED"};
    return state < 4 ? names[state] : "UNKNOWN";
}
