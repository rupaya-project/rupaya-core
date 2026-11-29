/* T046: SPEC.md §6.1 against tests/vectors/envelope.hex, plus byte-at-a-time framing. */
#include "rupx/envelope.h"
#include "rupx/error.h"
#include "rupx_test.h"
#include "vectors.h"

static int check(const rupx_vector *v, void *p) {
    uint8_t type;
    const uint8_t *payload;
    size_t payload_len, consumed;
    int err, *n = p;
    err = rupx_envelope_decode((rupx_net)v->input[0], v->input + 1, v->input_len - 1, &type,
                               &payload, &payload_len, &consumed);
    (*n)++;
    rupx_test_checks++;
    if (v->error) {
        if (strcmp(rupx_err_name(err), v->error) != 0) {
            fprintf(stderr, "%s: expected ERR:%s got %s\n", v->name, v->error, rupx_err_name(err));
            rupx_test_failures++;
        }
        return 0;
    }
    if (err != RUPX_OK || v->expected[0] != type || payload_len + 1 >= v->expected_len ||
        memcmp(payload, v->expected + 1, payload_len) != 0) {
        fprintf(stderr, "%s: decode mismatch (%s)\n", v->name, rupx_err_name(err));
        rupx_test_failures++;
        return 0;
    }
    {
        rupx_reader r;
        uint64_t want;
        rupx_reader_init(&r, v->expected + 1 + payload_len, v->expected_len - 1 - payload_len);
        rupx_read_varint(&r, &want);
        RUPX_CHECK_EQ_INT(consumed, want);
    }
    return 0;
}

RUPX_TEST(test_envelope_vectors) {
    int n = 0;
    RUPX_CHECK_EQ_INT(rupx_vectors_load(RUPX_VECTOR_DIR "/envelope.hex", check, &n), 13);
}

/* Every strict prefix of a valid envelope must be TRUNCATED, never an error or a success. */
RUPX_TEST(test_incremental_framing) {
    uint8_t buf[64], payload[20];
    rupx_writer w;
    size_t i, consumed, plen;
    const uint8_t *p;
    uint8_t type;
    memset(payload, 0x5a, sizeof payload);
    rupx_writer_init(&w, buf, sizeof buf);
    RUPX_CHECK_EQ_INT(rupx_envelope_encode(&w, RUPX_NET_REGTEST, RUPX_MSG_TX, payload, sizeof payload), RUPX_OK);
    for (i = 0; i < w.len; i++)
        RUPX_CHECK_EQ_INT(rupx_envelope_decode(RUPX_NET_REGTEST, buf, i, &type, &p, &plen, &consumed),
                          RUPX_ERR_TRUNCATED);
    RUPX_CHECK_EQ_INT(rupx_envelope_decode(RUPX_NET_REGTEST, buf, w.len, &type, &p, &plen, &consumed), RUPX_OK);
    RUPX_CHECK(consumed == w.len && type == RUPX_MSG_TX && plen == sizeof payload);
}

RUPX_TEST(test_networks) {
    RUPX_CHECK(memcmp(rupx_net_magic(RUPX_NET_MAINNET), "RUPX", 4) == 0);
    RUPX_CHECK(memcmp(rupx_net_magic(RUPX_NET_TESTNET), "rupt", 4) == 0);
    RUPX_CHECK(memcmp(rupx_net_magic(RUPX_NET_REGTEST), "rupr", 4) == 0);
    RUPX_CHECK_EQ_INT(rupx_net_default_port(RUPX_NET_MAINNET), 7865);
    RUPX_CHECK_EQ_INT(rupx_net_default_port(RUPX_NET_TESTNET), 17865);
    RUPX_CHECK_EQ_INT(rupx_net_default_port(RUPX_NET_REGTEST), 27865);
}

int main(void) {
    RUPX_RUN(test_envelope_vectors);
    RUPX_RUN(test_incremental_framing);
    RUPX_RUN(test_networks);
    return RUPX_TEST_RESULT();
}
