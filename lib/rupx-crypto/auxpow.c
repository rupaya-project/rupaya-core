/* SPEC.md §5.5 steps 1-4, in the order rupx_ref.auxpow_check runs them. Formats are Monero's and
 * P2Pool's (research.md R-2), checked against Monero mainnet block 3,000,000 (tests/unit/test_auxpow.c). */
#include "rupx/auxpow.h"

#include <stdlib.h>
#include <string.h>

#include "rupx/encoding.h"
#include "rupx/error.h"
#include "rupx/hash.h"

/* ---- Keccak-f[1600] and original Keccak-256 (rate 136, padding 0x01) ---- */
static const uint64_t RC[24] = {
    0x0000000000000001ULL, 0x0000000000008082ULL, 0x800000000000808AULL, 0x8000000080008000ULL,
    0x000000000000808BULL, 0x0000000080000001ULL, 0x8000000080008081ULL, 0x8000000000008009ULL,
    0x000000000000008AULL, 0x0000000000000088ULL, 0x0000000080008009ULL, 0x000000008000000AULL,
    0x000000008000808BULL, 0x800000000000008BULL, 0x8000000000008089ULL, 0x8000000000008003ULL,
    0x8000000000008002ULL, 0x8000000000000080ULL, 0x000000000000800AULL, 0x800000008000000AULL,
    0x8000000080008081ULL, 0x8000000000008080ULL, 0x0000000080000001ULL, 0x8000000080008008ULL};
static const unsigned ROTC[24] = {1, 3, 6, 10, 15, 21, 28, 36, 45, 55, 2, 14, 27, 41, 56, 8, 25, 43, 62, 18, 39, 61, 20, 44};
static const unsigned PILN[24] = {10, 7, 11, 17, 18, 3, 5, 16, 8, 21, 24, 4, 15, 23, 19, 13, 12, 2, 20, 14, 22, 9, 6, 1};

static uint64_t rol64(uint64_t x, unsigned n) {
    return (x << n) | (x >> (64 - n));
}

static void keccakf(uint64_t s[25]) {
    int r, i, j;
    for (r = 0; r < 24; r++) {
        uint64_t bc[5], t;
        for (i = 0; i < 5; i++) bc[i] = s[i] ^ s[i + 5] ^ s[i + 10] ^ s[i + 15] ^ s[i + 20];
        for (i = 0; i < 5; i++) {
            t = bc[(i + 4) % 5] ^ rol64(bc[(i + 1) % 5], 1);
            for (j = 0; j < 25; j += 5) s[j + i] ^= t;
        }
        t = s[1];
        for (i = 0; i < 24; i++) {
            uint64_t u = s[PILN[i]];
            s[PILN[i]] = rol64(t, ROTC[i]);
            t = u;
        }
        for (j = 0; j < 25; j += 5) {
            for (i = 0; i < 5; i++) bc[i] = s[j + i];
            for (i = 0; i < 5; i++) s[j + i] ^= (~bc[(i + 1) % 5]) & bc[(i + 2) % 5];
        }
        s[0] ^= RC[r];
    }
}

static uint64_t load64(const uint8_t *p) {
    uint64_t v = 0;
    int i;
    for (i = 7; i >= 0; i--) v = v << 8 | p[i];
    return v;
}

void rupx_keccak256(const uint8_t *in, size_t len, uint8_t out[32]) {
    uint64_t s[25] = {0};
    uint8_t last[136];
    size_t i;
    for (; len >= 136; in += 136, len -= 136) {
        for (i = 0; i < 17; i++) s[i] ^= load64(in + 8 * i);
        keccakf(s);
    }
    memset(last, 0, sizeof last);
    if (len) memcpy(last, in, len);
    last[len] = 0x01;
    last[135] |= 0x80;
    for (i = 0; i < 17; i++) s[i] ^= load64(last + 8 * i);
    keccakf(s);
    for (i = 0; i < 32; i++) out[i] = (uint8_t)(s[i / 8] >> (8 * (i % 8)));
}

static void kpair(const uint8_t a[32], const uint8_t b[32], uint8_t out[32]) {
    uint8_t buf[64];
    memcpy(buf, a, 32);
    memcpy(buf + 32, b, 32);
    rupx_keccak256(buf, 64, out);
}

/* ---- §5.5 Monero tree path ---- */
int rupx_monero_root_from_path(const uint8_t leaf[32], uint64_t index, uint64_t n, const uint8_t (*path)[32],
                               size_t path_len, uint8_t root[32]) {
    uint64_t cnt = 1, k, pos;
    uint8_t node[32];
    size_t used = 0;
    if (n == 0 || index >= n) return 0;
    if (n == 1) {
        if (path_len) return 0;
        memcpy(root, leaf, 32);
        return 1;
    }
    while (cnt * 2 <= n) cnt *= 2;
    k = 2 * cnt - n;
    if (index < k) {
        pos = index;
        memcpy(node, leaf, 32);
    } else {
        if (!path_len) return 0;
        if ((index - k) % 2 == 0) kpair(leaf, path[0], node);
        else kpair(path[0], leaf, node);
        used = 1;
        pos = k + (index - k) / 2;
    }
    for (; cnt > 1; cnt /= 2, pos /= 2) {
        if (used == path_len) return 0;
        if (pos & 1) kpair(path[used], node, node);
        else kpair(node, path[used], node);
        used++;
    }
    if (used != path_len) return 0;
    memcpy(root, node, 32);
    return 1;
}

size_t rupx_monero_tree_path(const uint8_t (*leaves)[32], size_t n, size_t index, uint8_t (*path)[32]) {
    uint8_t(*level)[32];
    size_t cnt = 1, k, i, m, pos, len = 0;
    if (n <= 1 || n > (1u << 20) || index >= n) return 0;
    while (cnt * 2 <= n) cnt *= 2;
    if (!(level = malloc(cnt * 32))) return 0;
    k = 2 * cnt - n;
    memcpy(level, leaves, k * 32);
    for (i = k, m = k; i < n; i += 2, m++) kpair(leaves[i], leaves[i + 1], level[m]);
    if (index < k) {
        pos = index;
    } else {
        memcpy(path[len++], leaves[k + ((index - k) ^ 1)], 32);
        pos = k + (index - k) / 2;
    }
    for (; cnt > 1; cnt /= 2, pos /= 2) {
        memcpy(path[len++], level[pos ^ 1], 32);
        for (i = 0; i < cnt / 2; i++) kpair(level[2 * i], level[2 * i + 1], level[i]);
    }
    free(level);
    return len;
}

/* ---- §5.5 steps 1-4 ---- */
/* Walk a §5.5 miner tx at r; on success r is just past its final 0x00. */
static int walk_miner_tx(rupx_reader *rr, const uint8_t **extra, size_t *extra_len) {
    rupx_reader r = *rr;
    uint64_t v, n, i;
    uint8_t t;
    if (rupx_read_varint(&r, &v) || v != 2 || rupx_read_varint(&r, &v) || rupx_read_varint(&r, &v) || v != 1 ||
        rupx_read_u8(&r, &t) || t != 0xff || rupx_read_varint(&r, &v) || rupx_read_varint(&r, &n) || n < 1)
        return 0;
    for (i = 0; i < n; i++) {
        uint8_t skip[33];
        if (rupx_read_varint(&r, &v) || rupx_read_u8(&r, &t) || (t != 2 && t != 3) ||
            rupx_read_raw(&r, skip, t == 2 ? 32 : 33))
            return 0;
    }
    if (rupx_read_bytes(&r, 2000, extra, extra_len) || rupx_read_u8(&r, &t) || t != 0) return 0;
    *rr = r;
    return 1;
}

static int parse_miner_tx(const uint8_t *tx, size_t len, const uint8_t **extra, size_t *extra_len) {
    rupx_reader r;
    rupx_reader_init(&r, tx, len);
    return walk_miner_tx(&r, extra, extra_len) && !rupx_reader_remaining(&r);
}

static int mm_field(const uint8_t *extra, size_t len, uint32_t *chains, uint32_t *nonce, uint8_t root[32]) {
    rupx_reader r, b;
    const uint8_t *body = NULL, *data;
    size_t blen = 0, dl, tags = 0;
    uint64_t depth, c;
    uint8_t t;
    unsigned bits;
    rupx_reader_init(&r, extra, len);
    while (rupx_reader_remaining(&r)) {
        rupx_read_u8(&r, &t);
        if (t == 0x00) { /* padding: zeros to the end */
            while (rupx_reader_remaining(&r)) {
                rupx_read_u8(&r, &t);
                if (t) return 0;
            }
        } else if (t == 0x01) {
            uint8_t pk[32];
            if (rupx_read_raw(&r, pk, 32)) return 0;
        } else if (t == 0x02 || t == 0x03 || t == 0xde) {
            if (rupx_read_bytes(&r, len, &data, &dl)) return 0;
            if (t == 0x03) {
                body = data;
                blen = dl;
                tags++;
            }
        } else if (t == 0x04) {
            if (rupx_read_varint(&r, &c) || c > len / 32 || rupx_reader_remaining(&r) < c * 32) return 0;
            r.pos += (size_t)c * 32;
        } else {
            return 0;
        }
    }
    if (tags != 1) return 0;
    rupx_reader_init(&b, body, blen);
    if (rupx_read_varint(&b, &depth) || rupx_read_raw(&b, root, 32) || rupx_reader_remaining(&b)) return 0;
    bits = (unsigned)(depth & 7) + 1;
    *chains = (uint32_t)((depth >> 3) & ((1u << bits) - 1)) + 1;
    if ((depth >> (3 + bits)) >> 32) return 0; /* the nonce is 32 bits; bits above it reserved */
    *nonce = (uint32_t)(depth >> (3 + bits));
    return 1;
}

int rupx_auxpow_check(const uint8_t *auxpow, size_t len, const uint8_t aux_hash[32], const uint8_t chain_id[32],
                      uint8_t blob[RUPX_MONERO_BLOB_MAX], size_t *blob_len, uint8_t seed[32]) {
    rupx_reader r, hr;
    const uint8_t *hdr, *tx, *extra;
    const uint8_t(*tx_path)[32], (*aux_path)[32];
    size_t hdr_len, tx_len, extra_len;
    uint64_t n_tx, n, m, v;
    uint32_t chains, nonce, slot = 0;
    uint8_t root[32], got[32], prefix_h[32], txid[32], parts[96], skip[36];
    rupx_writer w;

    /* 1. */
    rupx_reader_init(&r, auxpow, len);
    if (len > RUPX_AUXPOW_MAX || rupx_read_bytes(&r, 64, &hdr, &hdr_len) || rupx_read_bytes(&r, 2000, &tx, &tx_len) ||
        rupx_read_varint(&r, &n_tx) || n_tx < 1 || rupx_read_varint(&r, &n) || n > 32 || rupx_reader_remaining(&r) < n * 32)
        return RUPX_ERR_AUXPOW_FORMAT;
    tx_path = (const uint8_t(*)[32])(auxpow + r.pos);
    r.pos += (size_t)n * 32;
    if (rupx_read_varint(&r, &m) || m > 8 || rupx_reader_remaining(&r) != m * 32 + 32) return RUPX_ERR_AUXPOW_FORMAT;
    aux_path = (const uint8_t(*)[32])(auxpow + r.pos);
    memcpy(seed, auxpow + r.pos + m * 32, 32);
    rupx_reader_init(&hr, hdr, hdr_len);
    if (rupx_read_varint(&hr, &v) || rupx_read_varint(&hr, &v) || rupx_read_varint(&hr, &v) ||
        rupx_read_raw(&hr, skip, 36) || rupx_reader_remaining(&hr))
        return RUPX_ERR_AUXPOW_FORMAT;
    if (!parse_miner_tx(tx, tx_len, &extra, &extra_len)) return RUPX_ERR_AUXPOW_FORMAT;
    /* 2. */
    if (!mm_field(extra, extra_len, &chains, &nonce, root)) return RUPX_ERR_AUXPOW_TAG;
    /* 3. */
    if (chains > 1) {
        uint8_t buf[37], h[32];
        memcpy(buf, chain_id, 32);
        buf[32] = (uint8_t)nonce;
        buf[33] = (uint8_t)(nonce >> 8);
        buf[34] = (uint8_t)(nonce >> 16);
        buf[35] = (uint8_t)(nonce >> 24);
        buf[36] = 'm';
        rupx_sha256(buf, sizeof buf, h);
        slot = ((uint32_t)h[0] | (uint32_t)h[1] << 8 | (uint32_t)h[2] << 16 | (uint32_t)h[3] << 24) % chains;
    }
    if (!rupx_monero_root_from_path(aux_hash, slot, chains, aux_path, (size_t)m, got) || memcmp(got, root, 32) != 0)
        return RUPX_ERR_AUXPOW_COMMIT;
    /* 4. miner tx id = K(K(prefix) || K(0x00) || 0^32), prefix = all but the RingCT type byte */
    rupx_keccak256(tx, tx_len - 1, prefix_h);
    memcpy(parts, prefix_h, 32);
    rupx_keccak256(tx + tx_len - 1, 1, parts + 32);
    memset(parts + 64, 0, 32);
    rupx_keccak256(parts, 96, txid);
    if (!rupx_monero_root_from_path(txid, 0, n_tx, tx_path, (size_t)n, got)) return RUPX_ERR_AUXPOW_BRANCH;
    rupx_writer_init(&w, blob, RUPX_MONERO_BLOB_MAX);
    rupx_write_raw(&w, hdr, hdr_len);
    rupx_write_raw(&w, got, 32);
    rupx_write_varint(&w, n_tx);
    if (w.err) return RUPX_ERR_AUXPOW_FORMAT;
    *blob_len = w.len;
    return RUPX_OK;
}

int rupx_auxpow_from_monero_block(const uint8_t *blk, size_t len, const uint8_t (*aux_path)[32], size_t m,
                                  const uint8_t seed[32], uint8_t *out, size_t cap, size_t *out_len) {
    rupx_reader r;
    rupx_writer w;
    const uint8_t *extra, *hashes;
    size_t extra_len, hdr_end, tx_start, tx_end, path_len, i;
    uint64_t v, count;
    uint8_t (*leaves)[32], path[32][32], skip[36], parts[96];
    int ok;
    rupx_reader_init(&r, blk, len);
    if (rupx_read_varint(&r, &v) || rupx_read_varint(&r, &v) || rupx_read_varint(&r, &v) || rupx_read_raw(&r, skip, 36))
        return RUPX_ERR_AUXPOW_FORMAT;
    hdr_end = tx_start = r.pos;
    if (!walk_miner_tx(&r, &extra, &extra_len)) return RUPX_ERR_AUXPOW_FORMAT;
    tx_end = r.pos;
    if (rupx_read_varint(&r, &count) || count >= (1u << 20) || rupx_reader_remaining(&r) != count * 32 || m > 8)
        return RUPX_ERR_AUXPOW_FORMAT;
    hashes = blk + r.pos;
    if (!(leaves = malloc((size_t)(count + 1) * 32))) return RUPX_ERR_IO;
    rupx_keccak256(blk + tx_start, tx_end - tx_start - 1, parts); /* miner tx id, as in check step 4 */
    rupx_keccak256(blk + tx_end - 1, 1, parts + 32);
    memset(parts + 64, 0, 32);
    rupx_keccak256(parts, 96, leaves[0]);
    memcpy(leaves[1], hashes, (size_t)count * 32);
    path_len = rupx_monero_tree_path((const uint8_t(*)[32])leaves, (size_t)count + 1, 0, path);
    free(leaves);
    rupx_writer_init(&w, out, cap);
    rupx_write_bytes(&w, blk, hdr_end);
    rupx_write_bytes(&w, blk + tx_start, tx_end - tx_start);
    rupx_write_varint(&w, count + 1);
    rupx_write_varint(&w, path_len);
    for (i = 0; i < path_len; i++) rupx_write_raw(&w, path[i], 32);
    rupx_write_varint(&w, m);
    for (i = 0; i < m; i++) rupx_write_raw(&w, aux_path[i], 32);
    rupx_write_raw(&w, seed, 32);
    ok = !w.err && w.len <= RUPX_AUXPOW_MAX;
    *out_len = w.len;
    return ok ? RUPX_OK : RUPX_ERR_AUXPOW_FORMAT;
}
