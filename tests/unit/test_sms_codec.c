/* T081: concatenated binary SMS: 134-byte segments with UDH; a worst-case payment takes 2; any
 * arrival order works; an altered segment fails the envelope checksum. */
#include "rupx/encoding.h"
#include "rupx/error.h"
#include "rupx/offline.h"
#include "rupx/tx.h"
#include "rupx_test.h"

RUPX_TEST(test_segments) {
    uint8_t env[300], out[2048], payload[190];
    rupx_sms_segment segs[RUPX_SMS_MAX_SEGMENTS];
    rupx_sms_assembly a;
    rupx_writer w;
    size_t n, out_len, i;
    for (i = 0; i < sizeof payload; i++) payload[i] = (uint8_t)i;
    rupx_writer_init(&w, env, sizeof env);
    rupx_envelope_encode(&w, RUPX_NET_MAINNET, RUPX_MSG_TX, payload, sizeof payload); /* worst-case payment size */
    RUPX_CHECK_EQ_INT(rupx_sms_split(env, w.len, 0x42, segs, RUPX_SMS_MAX_SEGMENTS, &n), RUPX_OK);
    printf("%zu-byte envelope -> %zu SMS\n", w.len, n);
    RUPX_CHECK_EQ_INT(n, 2);
    RUPX_CHECK(segs[0].len == 140 && segs[0].ud[0] == 5 && segs[0].ud[4] == 2 && segs[1].ud[5] == 2);
    memset(&a, 0, sizeof a);
    RUPX_CHECK_EQ_INT(rupx_sms_add(&a, RUPX_NET_MAINNET, segs[1].ud, segs[1].len, out, sizeof out, &out_len), 0);
    RUPX_CHECK_EQ_INT(rupx_sms_add(&a, RUPX_NET_MAINNET, segs[0].ud, segs[0].len, out, sizeof out, &out_len), 1);
    RUPX_CHECK(out_len == w.len && memcmp(out, env, w.len) == 0); /* reverse order reassembled */

    segs[1].ud[50] ^= 0x01; /* an untrusted gateway flips a bit */
    RUPX_CHECK_EQ_INT(rupx_sms_add(&a, RUPX_NET_MAINNET, segs[0].ud, segs[0].len, out, sizeof out, &out_len), 0);
    RUPX_CHECK_EQ_INT(rupx_sms_add(&a, RUPX_NET_MAINNET, segs[1].ud, segs[1].len, out, sizeof out, &out_len),
                      -RUPX_ERR_BAD_CHECKSUM);
    {
        uint8_t big[RUPX_SMS_DATA * RUPX_SMS_MAX_SEGMENTS + 1];
        RUPX_CHECK_EQ_INT(rupx_sms_split(big, sizeof big, 1, segs, RUPX_SMS_MAX_SEGMENTS, &n), RUPX_ERR_TOO_LONG);
    }
    {
        static const uint8_t bad[] = {5, 0, 3, 9, 9, 1, 0}; /* claims 9 segments */
        RUPX_CHECK(rupx_sms_add(&a, RUPX_NET_MAINNET, bad, sizeof bad, out, sizeof out, &out_len) < 0);
    }
}

int main(void) {
    RUPX_RUN(test_segments);
    return RUPX_TEST_RESULT();
}
