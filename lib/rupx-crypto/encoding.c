/* SPEC.md §1.1–§1.3. Every read is bounds-checked; the first error sticks. */
#include "rupx/encoding.h"

#include <string.h>

void rupx_reader_init(rupx_reader *r, const uint8_t *data, size_t len) {
    r->data = data;
    r->len = len;
    r->pos = 0;
    r->err = RUPX_OK;
}

size_t rupx_reader_remaining(const rupx_reader *r) {
    return r->len - r->pos;
}

static int fail_r(rupx_reader *r, int err) {
    if (r->err == RUPX_OK) r->err = err;
    return r->err;
}

int rupx_read_raw(rupx_reader *r, uint8_t *out, size_t n) {
    if (r->err) return r->err;
    if (n > rupx_reader_remaining(r)) return fail_r(r, RUPX_ERR_TRUNCATED);
    if (n) memcpy(out, r->data + r->pos, n);
    r->pos += n;
    return RUPX_OK;
}

int rupx_read_u8(rupx_reader *r, uint8_t *out) {
    return rupx_read_raw(r, out, 1);
}

int rupx_read_u32(rupx_reader *r, uint32_t *out) {
    uint8_t b[4];
    int err = rupx_read_raw(r, b, 4);
    if (err) return err;
    *out = (uint32_t)b[0] | (uint32_t)b[1] << 8 | (uint32_t)b[2] << 16 | (uint32_t)b[3] << 24;
    return RUPX_OK;
}

int rupx_read_u64(rupx_reader *r, uint64_t *out) {
    uint8_t b[8];
    uint64_t v = 0;
    int i, err = rupx_read_raw(r, b, 8);
    if (err) return err;
    for (i = 7; i >= 0; i--) v = v << 8 | b[i];
    *out = v;
    return RUPX_OK;
}

/* §1.2: TRUNCATED, NONMINIMAL (multi-byte ending in 0x00), OVERFLOW (10th byte > 0x01). */
int rupx_read_varint(rupx_reader *r, uint64_t *out) {
    uint64_t v = 0;
    size_t i;
    if (r->err) return r->err;
    for (i = 0; i < RUPX_VARINT_MAX_LEN; i++) {
        uint8_t b;
        if (r->pos + i >= r->len) return fail_r(r, RUPX_ERR_TRUNCATED);
        b = r->data[r->pos + i];
        if (i == RUPX_VARINT_MAX_LEN - 1 && b > 0x01) return fail_r(r, RUPX_ERR_OVERFLOW);
        v |= (uint64_t)(b & 0x7f) << (7 * i);
        if (!(b & 0x80)) {
            if (i > 0 && b == 0) return fail_r(r, RUPX_ERR_NONMINIMAL);
            r->pos += i + 1;
            *out = v;
            return RUPX_OK;
        }
    }
    return fail_r(r, RUPX_ERR_OVERFLOW); /* unreachable: the 10th byte is ≤ 0x01 so has no high bit */
}

int rupx_read_bytes(rupx_reader *r, size_t max_len, const uint8_t **out, size_t *out_len) {
    uint64_t n;
    int err = rupx_read_varint(r, &n);
    if (err) return err;
    if (n > max_len) return fail_r(r, RUPX_ERR_TOO_LONG);
    if (n > rupx_reader_remaining(r)) return fail_r(r, RUPX_ERR_TRUNCATED);
    *out = r->data + r->pos;
    *out_len = (size_t)n;
    r->pos += (size_t)n;
    return RUPX_OK;
}

void rupx_writer_init(rupx_writer *w, uint8_t *data, size_t cap) {
    w->data = data;
    w->cap = cap;
    w->len = 0;
    w->err = RUPX_OK;
}

int rupx_write_raw(rupx_writer *w, const uint8_t *src, size_t n) {
    if (w->err) return w->err;
    if (n > w->cap - w->len) return w->err = RUPX_ERR_BUFFER_FULL;
    if (n) memcpy(w->data + w->len, src, n);
    w->len += n;
    return RUPX_OK;
}

int rupx_write_u8(rupx_writer *w, uint8_t v) {
    return rupx_write_raw(w, &v, 1);
}

int rupx_write_u32(rupx_writer *w, uint32_t v) {
    uint8_t b[4];
    int i;
    for (i = 0; i < 4; i++) b[i] = (uint8_t)(v >> (8 * i));
    return rupx_write_raw(w, b, 4);
}

int rupx_write_u64(rupx_writer *w, uint64_t v) {
    uint8_t b[8];
    int i;
    for (i = 0; i < 8; i++) b[i] = (uint8_t)(v >> (8 * i));
    return rupx_write_raw(w, b, 8);
}

int rupx_write_varint(rupx_writer *w, uint64_t v) {
    uint8_t b[RUPX_VARINT_MAX_LEN];
    size_t n = 0;
    do {
        uint8_t byte = (uint8_t)(v & 0x7f);
        v >>= 7;
        b[n++] = v ? (uint8_t)(byte | 0x80) : byte;
    } while (v);
    return rupx_write_raw(w, b, n);
}

int rupx_write_bytes(rupx_writer *w, const uint8_t *src, size_t n) {
    int err = rupx_write_varint(w, (uint64_t)n);
    return err ? err : rupx_write_raw(w, src, n);
}

size_t rupx_varint_size(uint64_t v) {
    size_t n = 1;
    while (v >>= 7) n++;
    return n;
}
