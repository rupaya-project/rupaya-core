/* Append-only block file: records of u32 len | block | checksum[4] (first 4 bytes of SHA-256).
 * Every append is fsync'd before it returns. On open, a torn or corrupt tail (power loss
 * mid-write) is detected and truncated, so the file always ends at a whole record. */
#ifndef RUPXD_BLOCKSTORE_H
#define RUPXD_BLOCKSTORE_H

#include <stddef.h>
#include <stdint.h>

typedef struct {
    int fd;
    uint64_t size;           /* bytes of valid records */
    uint64_t truncated_bytes; /* torn tail removed on open (0 if the file was clean) */
} rupx_blockstore;

int rupx_blockstore_open(rupx_blockstore *bs, const char *path);
/* Append and fsync. *offset receives the record's offset for rupx_blockstore_read. */
int rupx_blockstore_append(rupx_blockstore *bs, const uint8_t *block, size_t len, uint64_t *offset);
/* Read the block at offset into buf (cap bytes). */
int rupx_blockstore_read(rupx_blockstore *bs, uint64_t offset, uint8_t *buf, size_t cap, size_t *len);
/* Visit every stored block in order (for rebuilding chain state). cb returns non-zero to stop. */
typedef int (*rupx_blockstore_cb)(void *ctx, uint64_t offset, const uint8_t *block, size_t len);
int rupx_blockstore_scan(rupx_blockstore *bs, rupx_blockstore_cb cb, void *ctx);
void rupx_blockstore_close(rupx_blockstore *bs);

#endif
