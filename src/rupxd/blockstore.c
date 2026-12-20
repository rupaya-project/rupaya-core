#define _POSIX_C_SOURCE 200809L
#include "blockstore.h"

#include <fcntl.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include "rupx/block.h"
#include "rupx/os.h"
#include "rupx/error.h"
#include "rupx/hash.h"

#define REC_OVERHEAD 8

static int read_full(int fd, uint8_t *buf, size_t n, uint64_t off) {
    size_t done = 0;
    while (done < n) {
        ssize_t r = pread(fd, buf + done, n - done, (off_t)(off + done));
        if (r <= 0) return -1;
        done += (size_t)r;
    }
    return 0;
}

static int write_full(int fd, const uint8_t *buf, size_t n, uint64_t off) {
    size_t done = 0;
    while (done < n) {
        ssize_t r = pwrite(fd, buf + done, n - done, (off_t)(off + done));
        if (r <= 0) return -1;
        done += (size_t)r;
    }
    return 0;
}

/* Validate the record at off; on success *next is the following offset. */
static int check_record(int fd, uint64_t off, uint64_t file_size, uint8_t *buf, size_t cap,
                        size_t *len, uint64_t *next) {
    uint8_t hdr[4], sum[32], tail[4];
    uint32_t n;
    if (off + 4 > file_size || read_full(fd, hdr, 4, off)) return -1;
    n = (uint32_t)hdr[0] | (uint32_t)hdr[1] << 8 | (uint32_t)hdr[2] << 16 | (uint32_t)hdr[3] << 24;
    if (n == 0 || n > RUPX_MAX_BLOCK_SIZE || n > cap || off + REC_OVERHEAD + n > file_size) return -1;
    if (read_full(fd, buf, n, off + 4) || read_full(fd, tail, 4, off + 4 + n)) return -1;
    rupx_sha256(buf, n, sum);
    if (memcmp(sum, tail, 4) != 0) return -1;
    *len = n;
    *next = off + REC_OVERHEAD + n;
    return 0;
}

int rupx_blockstore_open(rupx_blockstore *bs, const char *path) {
    struct stat st;
    uint8_t *buf;
    uint64_t off = 0, next;
    size_t len;
    memset(bs, 0, sizeof *bs);
    if ((bs->fd = open(path, O_RDWR | O_CREAT | O_BINARY, 0600)) < 0) return RUPX_ERR_IO;
    if (fstat(bs->fd, &st) != 0 || !(buf = malloc(RUPX_MAX_BLOCK_SIZE))) return RUPX_ERR_IO;
    while (check_record(bs->fd, off, (uint64_t)st.st_size, buf, RUPX_MAX_BLOCK_SIZE, &len, &next) == 0)
        off = next;
    free(buf);
    if (off < (uint64_t)st.st_size) {
        bs->truncated_bytes = (uint64_t)st.st_size - off;
        if (ftruncate(bs->fd, (off_t)off) != 0 || fsync(bs->fd) != 0) return RUPX_ERR_IO;
    }
    bs->size = off;
    return RUPX_OK;
}

int rupx_blockstore_append(rupx_blockstore *bs, const uint8_t *block, size_t len, uint64_t *offset) {
    uint8_t hdr[4], sum[32];
    if (len == 0 || len > RUPX_MAX_BLOCK_SIZE) return RUPX_ERR_BLOCK_TOO_LARGE;
    hdr[0] = (uint8_t)len; hdr[1] = (uint8_t)(len >> 8); hdr[2] = (uint8_t)(len >> 16); hdr[3] = (uint8_t)(len >> 24);
    rupx_sha256(block, len, sum);
    if (write_full(bs->fd, hdr, 4, bs->size) || write_full(bs->fd, block, len, bs->size + 4) ||
        write_full(bs->fd, sum, 4, bs->size + 4 + len) || fsync(bs->fd) != 0)
        return RUPX_ERR_IO;
    *offset = bs->size;
    bs->size += REC_OVERHEAD + len;
    return RUPX_OK;
}

int rupx_blockstore_read(rupx_blockstore *bs, uint64_t offset, uint8_t *buf, size_t cap, size_t *len) {
    uint64_t next;
    return check_record(bs->fd, offset, bs->size, buf, cap, len, &next) == 0 ? RUPX_OK : RUPX_ERR_IO;
}

int rupx_blockstore_scan(rupx_blockstore *bs, rupx_blockstore_cb cb, void *ctx) {
    uint8_t *buf = malloc(RUPX_MAX_BLOCK_SIZE);
    uint64_t off = 0, next;
    size_t len;
    if (!buf) return RUPX_ERR_IO;
    while (off < bs->size && check_record(bs->fd, off, bs->size, buf, RUPX_MAX_BLOCK_SIZE, &len, &next) == 0) {
        if (cb(ctx, off, buf, len)) break;
        off = next;
    }
    free(buf);
    return RUPX_OK;
}

void rupx_blockstore_close(rupx_blockstore *bs) {
    if (bs->fd >= 0) close(bs->fd);
    bs->fd = -1;
}
