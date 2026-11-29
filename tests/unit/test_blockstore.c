/* T050: append-only block store, including a torn tail after simulated power loss. */
#define _POSIX_C_SOURCE 200809L
#include "blockstore.h"
#include "rupx/error.h"
#include "rupx_test.h"

#include <fcntl.h>
#include <stdlib.h>
#include <unistd.h>

static char path[256];
static uint8_t blk[3][1000], out[2000];

static int count_cb(void *ctx, uint64_t off, const uint8_t *b, size_t len) {
    (void)off; (void)b; (void)len;
    (*(int *)ctx)++;
    return 0;
}

RUPX_TEST(test_append_read_scan) {
    rupx_blockstore bs;
    uint64_t off[3];
    size_t len;
    int i, n = 0;
    for (i = 0; i < 3; i++) memset(blk[i], 'a' + i, sizeof blk[i]);
    RUPX_CHECK_EQ_INT(rupx_blockstore_open(&bs, path), RUPX_OK);
    for (i = 0; i < 3; i++) RUPX_CHECK_EQ_INT(rupx_blockstore_append(&bs, blk[i], 100 * (i + 1), &off[i]), RUPX_OK);
    RUPX_CHECK_EQ_INT(rupx_blockstore_read(&bs, off[1], out, sizeof out, &len), RUPX_OK);
    RUPX_CHECK(len == 200 && out[0] == 'b' && out[199] == 'b');
    rupx_blockstore_close(&bs);
    RUPX_CHECK_EQ_INT(rupx_blockstore_open(&bs, path), RUPX_OK);
    RUPX_CHECK_EQ_INT(bs.truncated_bytes, 0);
    rupx_blockstore_scan(&bs, count_cb, &n);
    RUPX_CHECK_EQ_INT(n, 3);
    rupx_blockstore_close(&bs);
}

/* A partial record at the end (crash between write and fsync) is cut off on reopen, and new
 * appends continue from the last whole record. */
RUPX_TEST(test_torn_tail_truncated) {
    rupx_blockstore bs;
    uint64_t off;
    int fd, n = 0;
    static const uint8_t partial[] = {0xe8, 0x03, 0x00, 0x00, 'z', 'z', 'z'};
    fd = open(path, O_WRONLY | O_APPEND);
    RUPX_CHECK(write(fd, partial, sizeof partial) == (ssize_t)sizeof partial);
    close(fd);
    RUPX_CHECK_EQ_INT(rupx_blockstore_open(&bs, path), RUPX_OK);
    RUPX_CHECK_EQ_INT(bs.truncated_bytes, sizeof partial);
    RUPX_CHECK_EQ_INT(rupx_blockstore_append(&bs, blk[0], 50, &off), RUPX_OK);
    rupx_blockstore_scan(&bs, count_cb, &n);
    RUPX_CHECK_EQ_INT(n, 4);
    rupx_blockstore_close(&bs);
}

/* A flipped byte inside the last record fails its checksum and that record is dropped. */
RUPX_TEST(test_corrupt_last_record) {
    rupx_blockstore bs;
    int fd, n = 0;
    uint8_t x = 0xff;
    off_t end;
    fd = open(path, O_RDWR);
    end = lseek(fd, 0, SEEK_END);
    RUPX_CHECK(pwrite(fd, &x, 1, end - 10) == 1);
    close(fd);
    RUPX_CHECK_EQ_INT(rupx_blockstore_open(&bs, path), RUPX_OK);
    RUPX_CHECK(bs.truncated_bytes == 58); /* 4 + 50 + 4 */
    rupx_blockstore_scan(&bs, count_cb, &n);
    RUPX_CHECK_EQ_INT(n, 3);
    rupx_blockstore_close(&bs);
}

int main(void) {
    snprintf(path, sizeof path, "%s/rupx_blockstore_%d.dat", getenv("TMPDIR") ? getenv("TMPDIR") : ".", (int)getpid());
    unlink(path);
    RUPX_RUN(test_append_read_scan);
    RUPX_RUN(test_torn_tail_truncated);
    RUPX_RUN(test_corrupt_last_record);
    unlink(path);
    return RUPX_TEST_RESULT();
}
