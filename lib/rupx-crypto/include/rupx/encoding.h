/* SPEC.md §1.1–§1.3: fixed integers, varints, byte strings. No heap, never reads past the buffer. */
#ifndef RUPX_ENCODING_H
#define RUPX_ENCODING_H

#include <stddef.h>
#include <stdint.h>

#include "rupx/error.h"

#define RUPX_VARINT_MAX_LEN 10

/* A reader over a caller-owned buffer. The first error sticks: later reads fail with it too. */
typedef struct {
    const uint8_t *data;
    size_t len;
    size_t pos;
    int err;
} rupx_reader;

void rupx_reader_init(rupx_reader *r, const uint8_t *data, size_t len);
int rupx_read_u8(rupx_reader *r, uint8_t *out);
int rupx_read_u32(rupx_reader *r, uint32_t *out);
int rupx_read_u64(rupx_reader *r, uint64_t *out);
int rupx_read_varint(rupx_reader *r, uint64_t *out);
/* Copies exactly n bytes. */
int rupx_read_raw(rupx_reader *r, uint8_t *out, size_t n);
/* SPEC.md §1.3: varint length (rejected if > max_len) then data; *out points into the buffer. */
int rupx_read_bytes(rupx_reader *r, size_t max_len, const uint8_t **out, size_t *out_len);
/* Bytes left unread. */
size_t rupx_reader_remaining(const rupx_reader *r);

/* A writer into a caller-owned buffer. Overflow sets err = RUPX_ERR_BUFFER_FULL and sticks. */
typedef struct {
    uint8_t *data;
    size_t cap;
    size_t len;
    int err;
} rupx_writer;

void rupx_writer_init(rupx_writer *w, uint8_t *data, size_t cap);
int rupx_write_u8(rupx_writer *w, uint8_t v);
int rupx_write_u32(rupx_writer *w, uint32_t v);
int rupx_write_u64(rupx_writer *w, uint64_t v);
int rupx_write_varint(rupx_writer *w, uint64_t v);
int rupx_write_raw(rupx_writer *w, const uint8_t *src, size_t n);
int rupx_write_bytes(rupx_writer *w, const uint8_t *src, size_t n);

/* Length of the minimal encoding of v (1..10). */
size_t rupx_varint_size(uint64_t v);

#endif
