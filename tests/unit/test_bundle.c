/* T080: .rupxb round trip; a truncated bundle delivers what is whole and reports the rest. */
#include <stdlib.h>
#include <unistd.h>

#include "rupx/error.h"
#include "rupx/offline.h"
#include "rupx_test.h"

static uint8_t got[8][4096];
static size_t got_len[8], n_got;

static void collect(void *ctx, const uint8_t *env, size_t len) {
    (void)ctx;
    if (n_got < 8) { memcpy(got[n_got], env, len); got_len[n_got++] = len; }
}

RUPX_TEST(test_round_trip_and_truncation) {
    uint8_t env[3][600], payload[500];
    const uint8_t *envs[3];
    size_t lens[3], i;
    char path[256];
    FILE *f;
    long size;
    snprintf(path, sizeof path, "%s/rupx_bundle_%d.rupxb", getenv("TMPDIR") ? getenv("TMPDIR") : ".", (int)getpid());
    for (i = 0; i < 3; i++) {
        rupx_writer w;
        memset(payload, (int)('a' + i), sizeof payload);
        rupx_writer_init(&w, env[i], sizeof env[i]);
        rupx_envelope_encode(&w, RUPX_NET_REGTEST, RUPX_MSG_TX, payload, 100 * (i + 1));
        envs[i] = env[i];
        lens[i] = w.len;
    }
    RUPX_CHECK_EQ_INT(rupx_bundle_write(path, RUPX_NET_REGTEST, envs, lens, 3), RUPX_OK);
    n_got = 0;
    RUPX_CHECK_EQ_INT(rupx_bundle_read(path, RUPX_NET_REGTEST, collect, NULL), 3);
    for (i = 0; i < 3; i++) RUPX_CHECK(got_len[i] == lens[i] && memcmp(got[i], env[i], lens[i]) == 0);
    n_got = 0;
    RUPX_CHECK_EQ_INT(rupx_bundle_read(path, RUPX_NET_MAINNET, collect, NULL), -RUPX_ERR_BAD_MAGIC); /* other net */
    RUPX_CHECK_EQ_INT(n_got, 0);

    /* Cut the file in the middle of the last envelope (e.g. a USB stick pulled mid-copy). */
    f = fopen(path, "rb+");
    fseek(f, 0, SEEK_END);
    size = ftell(f);
    fclose(f);
    RUPX_CHECK(truncate(path, size - 50) == 0);
    n_got = 0;
    RUPX_CHECK_EQ_INT(rupx_bundle_read(path, RUPX_NET_REGTEST, collect, NULL), -RUPX_ERR_TRUNCATED);
    RUPX_CHECK_EQ_INT(n_got, 2); /* the two whole envelopes still arrive */
    RUPX_CHECK(truncate(path, 4) == 0);
    RUPX_CHECK_EQ_INT(rupx_bundle_read(path, RUPX_NET_REGTEST, collect, NULL), -RUPX_ERR_TRUNCATED);
    unlink(path);
}

int main(void) {
    RUPX_RUN(test_round_trip_and_truncation);
    return RUPX_TEST_RESULT();
}
