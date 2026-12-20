/* Offline encodings (research.md R-9). None of this is consensus: every envelope still carries its
 * own checksum, and every transaction or block inside is validated by the node as usual. */
#define _POSIX_C_SOURCE 200809L
#include "rupx/offline.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "rupx/encoding.h"
#include "rupx/error.h"
#include "rupx/os.h"

/* ---------------- base45 (RFC 9285) ---------------- */
static const char B45[] = "0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZ $%*+-./:";

size_t rupx_base45_encoded_len(size_t n) {
    return n / 2 * 3 + (n % 2) * 2;
}

void rupx_base45_encode(const uint8_t *in, size_t n, char *out) {
    size_t i, o = 0;
    for (i = 0; i + 1 < n; i += 2) {
        unsigned v = (unsigned)in[i] * 256u + in[i + 1];
        out[o++] = B45[v % 45];
        out[o++] = B45[v / 45 % 45];
        out[o++] = B45[v / 2025];
    }
    if (n % 2) {
        out[o++] = B45[in[n - 1] % 45];
        out[o++] = B45[in[n - 1] / 45];
    }
    out[o] = '\0';
}

static int b45v(char c) {
    const char *p = c ? strchr(B45, c) : NULL;
    return p ? (int)(p - B45) : -1;
}

long rupx_base45_decode(const char *in, size_t n, uint8_t *out, size_t cap) {
    size_t i, o = 0;
    if (n % 3 == 1) return -1;
    for (i = 0; i < n; i += 3) {
        int c = b45v(in[i]), d = i + 1 < n ? b45v(in[i + 1]) : -1;
        if (c < 0 || d < 0) return -1;
        if (i + 2 < n) {
            int e = b45v(in[i + 2]);
            unsigned long v;
            if (e < 0) return -1;
            v = (unsigned long)c + (unsigned long)d * 45 + (unsigned long)e * 2025;
            if (v > 65535 || o + 2 > cap) return -1;
            out[o++] = (uint8_t)(v >> 8);
            out[o++] = (uint8_t)v;
        } else {
            unsigned v = (unsigned)c + (unsigned)d * 45;
            if (v > 255 || o + 1 > cap) return -1;
            out[o++] = (uint8_t)v;
        }
    }
    return (long)o;
}

int rupx_text_encode(const uint8_t *env, size_t len, char *out, size_t cap) {
    size_t p = strlen(RUPX_TEXT_PREFIX);
    if (p + rupx_base45_encoded_len(len) + 1 > cap) return RUPX_ERR_BUFFER_FULL;
    memcpy(out, RUPX_TEXT_PREFIX, p);
    rupx_base45_encode(env, len, out + p);
    return RUPX_OK;
}

long rupx_text_decode(const char *text, uint8_t *env, size_t cap) {
    size_t p = strlen(RUPX_TEXT_PREFIX), n;
    while (*text == ' ' || *text == '\n' || *text == '\r') text++;
    if (strncmp(text, RUPX_TEXT_PREFIX, p) != 0) return -1;
    text += p;
    n = strlen(text);
    while (n && (text[n - 1] == '\n' || text[n - 1] == '\r')) n--; /* base45 has spaces: keep those */
    return rupx_base45_decode(text, n, env, cap);
}

/* ---------------- .rupxb bundles ---------------- */
static const char BUNDLE_MAGIC[8] = {'R', 'U', 'P', 'X', 'B', '0', '1', '\n'};

int rupx_bundle_begin(rupx_bundle_writer *w, const char *path, rupx_net net) {
    uint8_t netb = (uint8_t)net;
    snprintf(w->path, sizeof w->path, "%s", path);
    snprintf(w->tmp, sizeof w->tmp, "%s.tmp", path);
    if (!(w->f = fopen(w->tmp, "wb"))) return RUPX_ERR_IO;
    w->ok = fwrite(BUNDLE_MAGIC, 1, 8, w->f) == 8 && fwrite(&netb, 1, 1, w->f) == 1;
    return w->ok ? RUPX_OK : RUPX_ERR_IO;
}

int rupx_bundle_add(rupx_bundle_writer *w, const uint8_t *env, size_t len) {
    w->ok = w->ok && fwrite(env, 1, len, w->f) == len;
    return w->ok ? RUPX_OK : RUPX_ERR_IO;
}

int rupx_bundle_end(rupx_bundle_writer *w) {
    int ok = w->ok && fflush(w->f) == 0 && fsync(fileno(w->f)) == 0;
    ok = fclose(w->f) == 0 && ok;
    w->f = NULL;
    if (!ok || rename(w->tmp, w->path) != 0) { /* never leave a half-written bundle under its name */
        remove(w->tmp);
        return RUPX_ERR_IO;
    }
    return RUPX_OK;
}

int rupx_bundle_write(const char *path, rupx_net net, const uint8_t *const *envs, const size_t *lens, size_t n) {
    rupx_bundle_writer w;
    size_t i;
    if (rupx_bundle_begin(&w, path, net) != RUPX_OK) {
        if (w.f) { fclose(w.f); remove(w.tmp); }
        return RUPX_ERR_IO;
    }
    for (i = 0; i < n; i++) rupx_bundle_add(&w, envs[i], lens[i]);
    return rupx_bundle_end(&w);
}

long rupx_bundle_read(const char *path, rupx_net net, rupx_bundle_cb cb, void *ctx) {
    FILE *f = fopen(path, "rb");
    uint8_t *buf;
    long size = -1, count = 0;
    size_t pos = 9;
    if (!f) return -RUPX_ERR_IO;
    if (fseek(f, 0, SEEK_END) || (size = ftell(f)) < 9 || size > (64L << 20) || fseek(f, 0, SEEK_SET) ||
        !(buf = malloc((size_t)size))) {
        fclose(f);
        return size >= 0 && size < 9 ? -RUPX_ERR_TRUNCATED : -RUPX_ERR_IO;
    }
    if (fread(buf, 1, (size_t)size, f) != (size_t)size) {
        fclose(f);
        free(buf);
        return -RUPX_ERR_IO;
    }
    fclose(f);
    if (memcmp(buf, BUNDLE_MAGIC, 8) != 0 || buf[8] != (uint8_t)net) {
        free(buf);
        return -RUPX_ERR_BAD_MAGIC;
    }
    while (pos < (size_t)size) {
        uint8_t type;
        const uint8_t *payload;
        size_t plen, used;
        int err = rupx_envelope_decode(net, buf + pos, (size_t)size - pos, &type, &payload, &plen, &used);
        if (err) {
            free(buf);
            return -err; /* the envelopes before this point were delivered */
        }
        cb(ctx, buf + pos, used);
        pos += used;
        count++;
    }
    free(buf);
    return count;
}

/* ---------------- binary concatenated SMS ---------------- */
int rupx_sms_split(const uint8_t *env, size_t len, uint8_t ref, rupx_sms_segment *segs, size_t cap, size_t *n) {
    size_t total = (len + RUPX_SMS_DATA - 1) / RUPX_SMS_DATA, i;
    if (len == 0 || total > RUPX_SMS_MAX_SEGMENTS || total > cap) return RUPX_ERR_TOO_LONG;
    for (i = 0; i < total; i++) {
        size_t take = len - i * RUPX_SMS_DATA < RUPX_SMS_DATA ? len - i * RUPX_SMS_DATA : RUPX_SMS_DATA;
        uint8_t *u = segs[i].ud;
        u[0] = 0x05; /* UDH length */
        u[1] = 0x00; /* IEI: concatenated short message, 8-bit reference */
        u[2] = 0x03;
        u[3] = ref;
        u[4] = (uint8_t)total;
        u[5] = (uint8_t)(i + 1);
        memcpy(u + 6, env + i * RUPX_SMS_DATA, take);
        segs[i].len = 6 + take;
    }
    *n = total;
    return RUPX_OK;
}

int rupx_sms_add(rupx_sms_assembly *a, rupx_net net, const uint8_t *ud, size_t ud_len, uint8_t *env, size_t cap,
                 size_t *env_len) {
    uint8_t ref, total, seq, type;
    const uint8_t *payload;
    size_t plen, used, i, n = 0;
    if (ud_len < 7 || ud[0] != 0x05 || ud[1] != 0x00 || ud[2] != 0x03) return -RUPX_ERR_BAD_MAGIC;
    ref = ud[3];
    total = ud[4];
    seq = ud[5];
    if (total == 0 || total > RUPX_SMS_MAX_SEGMENTS || seq == 0 || seq > total || ud_len - 6 > RUPX_SMS_DATA)
        return -RUPX_ERR_RANGE;
    if (a->total != total || a->ref != ref) { /* a new message from this sender */
        memset(a, 0, sizeof *a);
        a->ref = ref;
        a->total = total;
    }
    if (!a->got[seq - 1]) {
        a->got[seq - 1] = 1;
        a->have++;
    }
    memcpy(a->data[seq - 1], ud + 6, ud_len - 6);
    a->len[seq - 1] = ud_len - 6;
    if (a->have < a->total) return 0;
    for (i = 0; i < a->total; i++) {
        if (n + a->len[i] > cap) return -RUPX_ERR_BUFFER_FULL;
        memcpy(env + n, a->data[i], a->len[i]);
        n += a->len[i];
    }
    memset(a, 0, sizeof *a);
    /* An altered or mismatched segment fails the envelope checksum here. */
    if (rupx_envelope_decode(net, env, n, &type, &payload, &plen, &used) != RUPX_OK || used != n) return -RUPX_ERR_BAD_CHECKSUM;
    *env_len = n;
    return 1;
}

/* ---------------- fountain code ---------------- */
/* Frame: "RF" | u32 total length | u32 seq | RUPX_FOUNTAIN_BLOCK bytes. Degrees follow the ideal
 * soliton distribution, sampled with integer arithmetic only so every platform agrees. */
#define FHDR 10

static uint64_t prng(uint64_t *s) {
    uint64_t x = *s;
    x ^= x << 13;
    x ^= x >> 7;
    x ^= x << 17;
    return *s = x;
}

/* Fills idx with the frame's source-block indices; returns the degree. */
static size_t frame_indices(uint32_t seq, size_t k, size_t *idx, size_t *scratch) {
    uint64_t s = (uint64_t)seq * 0x9e3779b97f4a7c15ULL + 0x632be59bd9b4e019ULL, r;
    size_t d, i;
    if (seq < k) {
        idx[0] = seq;
        return 1; /* systematic: the plain blocks come first */
    }
    r = prng(&s) >> 32; /* u in [0, 2^32) */
    if (r < ((uint64_t)1 << 32) / k) {
        d = 1;
    } else {
        /* smallest d with 1/k + 1 - 1/d >= u, i.e. d = ceil(2^32 / (2^32 + 2^32/k - r)) */
        uint64_t den = ((uint64_t)1 << 32) + ((uint64_t)1 << 32) / k - r;
        d = (size_t)((((uint64_t)1 << 32) + den - 1) / den);
        if (d > k) d = k;
    }
    for (i = 0; i < k; i++) scratch[i] = i;
    for (i = 0; i < d; i++) { /* partial Fisher-Yates: d distinct indices */
        size_t j = i + (size_t)(prng(&s) % (k - i)), t = scratch[i];
        scratch[i] = scratch[j];
        scratch[j] = t;
        idx[i] = scratch[i];
    }
    return d;
}

void rupx_fountain_frame_make(const uint8_t *data, size_t len, uint32_t seq, rupx_fountain_frame *f) {
    size_t k = (len + RUPX_FOUNTAIN_BLOCK - 1) / RUPX_FOUNTAIN_BLOCK, d, i, j;
    size_t *idx = malloc(k * sizeof *idx), *scratch = malloc(k * sizeof *scratch);
    uint8_t *out = f->buf + FHDR;
    f->buf[0] = 'R';
    f->buf[1] = 'F';
    for (i = 0; i < 4; i++) {
        f->buf[2 + i] = (uint8_t)(len >> (8 * i));
        f->buf[6 + i] = (uint8_t)(seq >> (8 * i));
    }
    memset(out, 0, RUPX_FOUNTAIN_BLOCK);
    f->len = FHDR + RUPX_FOUNTAIN_BLOCK;
    if (!idx || !scratch) {
        free(idx);
        free(scratch);
        return;
    }
    d = frame_indices(seq, k, idx, scratch);
    for (i = 0; i < d; i++) {
        size_t off = idx[i] * RUPX_FOUNTAIN_BLOCK, n = len - off < RUPX_FOUNTAIN_BLOCK ? len - off : RUPX_FOUNTAIN_BLOCK;
        for (j = 0; j < n; j++) out[j] ^= data[off + j];
    }
    free(idx);
    free(scratch);
}

typedef struct equation {
    size_t *idx;
    size_t deg;
    uint8_t data[RUPX_FOUNTAIN_BLOCK];
    struct equation *next;
} equation;

struct rupx_fountain_decoder {
    size_t len, k, known;
    uint8_t *blocks;
    uint8_t *have;
    size_t *scratch;
    equation *pending;
};

rupx_fountain_decoder *rupx_fountain_new(void) {
    return calloc(1, sizeof(rupx_fountain_decoder));
}

static void xor_into(uint8_t *dst, const uint8_t *src) {
    size_t i;
    for (i = 0; i < RUPX_FOUNTAIN_BLOCK; i++) dst[i] ^= src[i];
}

/* Remove known blocks from an equation; returns its remaining degree. */
static size_t reduce(rupx_fountain_decoder *d, equation *e) {
    size_t i = 0;
    while (i < e->deg) {
        if (d->have[e->idx[i]]) {
            xor_into(e->data, d->blocks + e->idx[i] * RUPX_FOUNTAIN_BLOCK);
            e->idx[i] = e->idx[--e->deg];
        } else {
            i++;
        }
    }
    return e->deg;
}

int rupx_fountain_add(rupx_fountain_decoder *d, const uint8_t *frame, size_t len) {
    uint32_t total = 0, seq = 0;
    size_t i;
    equation *e;
    int progress = 1;
    if (len != FHDR + RUPX_FOUNTAIN_BLOCK || frame[0] != 'R' || frame[1] != 'F') return 0;
    for (i = 0; i < 4; i++) {
        total |= (uint32_t)frame[2 + i] << (8 * i);
        seq |= (uint32_t)frame[6 + i] << (8 * i);
    }
    if (total == 0 || total > (64u << 20)) return 0;
    if (!d->blocks) {
        d->len = total;
        d->k = (total + RUPX_FOUNTAIN_BLOCK - 1) / RUPX_FOUNTAIN_BLOCK;
        d->blocks = calloc(d->k, RUPX_FOUNTAIN_BLOCK);
        d->have = calloc(d->k, 1);
        d->scratch = malloc(d->k * sizeof *d->scratch);
        if (!d->blocks || !d->have || !d->scratch) return 0;
    } else if (total != d->len) {
        return 0; /* a frame from some other payload */
    }
    if (d->known == d->k) return 1;
    if (!(e = calloc(1, sizeof *e)) || !(e->idx = malloc(d->k * sizeof *e->idx))) {
        free(e);
        return 0;
    }
    e->deg = frame_indices(seq, d->k, e->idx, d->scratch);
    memcpy(e->data, frame + FHDR, RUPX_FOUNTAIN_BLOCK);
    e->next = d->pending;
    d->pending = e;
    while (progress) { /* peeling: any degree-1 equation reveals a block */
        equation **pp = &d->pending;
        progress = 0;
        while ((e = *pp)) {
            size_t deg = reduce(d, e);
            if (deg <= 1) {
                if (deg == 1 && !d->have[e->idx[0]]) {
                    memcpy(d->blocks + e->idx[0] * RUPX_FOUNTAIN_BLOCK, e->data, RUPX_FOUNTAIN_BLOCK);
                    d->have[e->idx[0]] = 1;
                    d->known++;
                    progress = 1;
                }
                *pp = e->next;
                free(e->idx);
                free(e);
            } else {
                pp = &e->next;
            }
        }
    }
    return d->known == d->k;
}

const uint8_t *rupx_fountain_data(const rupx_fountain_decoder *d, size_t *len) {
    *len = d->len;
    return d->known == d->k ? d->blocks : NULL;
}

void rupx_fountain_free(rupx_fountain_decoder *d) {
    if (!d) return;
    while (d->pending) {
        equation *e = d->pending;
        d->pending = e->next;
        free(e->idx);
        free(e);
    }
    free(d->blocks);
    free(d->have);
    free(d->scratch);
    free(d);
}
