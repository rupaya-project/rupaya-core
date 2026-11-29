/* T079: base45 (RFC 9285 examples), a worst-case standard payment fits one version-<=10 ECC-M QR,
 * and fountain frames round-trip a 1 MB block with 20% of frames lost. */
#include <stdlib.h>
#include <unistd.h>

#include "rupx/encoding.h"
#include "rupx/error.h"
#include "rupx/offline.h"
#include "rupx/qr.h"
#include "rupx/tx.h"
#include "rupx_test.h"

RUPX_TEST(test_base45_rfc9285) {
    static const struct { const char *in, *out; } v[] = {
        {"AB", "BB8"}, {"Hello!!", "%69 VD92EX0"}, {"base-45", "UJCLQE7W581"}, {"ietf!", "QED8WEX0"}};
    size_t i;
    for (i = 0; i < sizeof v / sizeof v[0]; i++) {
        char enc[64];
        uint8_t dec[64];
        rupx_base45_encode((const uint8_t *)v[i].in, strlen(v[i].in), enc);
        RUPX_CHECK(strcmp(enc, v[i].out) == 0);
        RUPX_CHECK_EQ_INT(rupx_base45_decode(v[i].out, strlen(v[i].out), dec, sizeof dec), (long)strlen(v[i].in));
        RUPX_CHECK(memcmp(dec, v[i].in, strlen(v[i].in)) == 0);
    }
    {
        uint8_t d[8];
        RUPX_CHECK_EQ_INT(rupx_base45_decode("GGW", 3, d, sizeof d), -1); /* 65536+: out of range */
        RUPX_CHECK_EQ_INT(rupx_base45_decode("A", 1, d, sizeof d), -1);   /* bad length */
        RUPX_CHECK_EQ_INT(rupx_base45_decode("a1", 2, d, sizeof d), -1);  /* lowercase is not base45 */
    }
}

/* A worst-case standard payment (190 B: max amounts, 5-byte sequence) in an envelope. */
static size_t worst_payment_env(uint8_t *env, size_t cap) {
    uint8_t tx[256], key[32], txid[32], sig[64];
    rupx_writer w, e;
    rupx_txout o;
    memset(key, 0x11, 32); memset(txid, 0x22, 32); memset(sig, 0x33, 64);
    rupx_writer_init(&w, tx, sizeof tx);
    rupx_write_varint(&w, 1); rupx_write_varint(&w, 1); rupx_write_raw(&w, txid, 32);
    rupx_write_varint(&w, 1); rupx_write_varint(&w, 0xFFFFFFFFu); rupx_write_varint(&w, 2);
    o.type = RUPX_PAY_KEY; o.payload = key; o.payload_len = 32; o.amount = RUPX_MAX_SUPPLY;
    rupx_write_txout(&w, &o); rupx_write_txout(&w, &o);
    rupx_write_varint(&w, 0); rupx_write_varint(&w, 1); rupx_write_bytes(&w, sig, 64);
    rupx_writer_init(&e, env, cap);
    rupx_envelope_encode(&e, RUPX_NET_MAINNET, RUPX_MSG_TX, tx, w.len);
    return e.len;
}

RUPX_TEST(test_payment_fits_one_qr) {
    uint8_t env[512], back[512];
    char text[512], path[256];
    size_t len = worst_payment_env(env, sizeof env);
    int version = 0;
    RUPX_CHECK(len <= RUPX_QR_MAX_ENVELOPE);
    RUPX_CHECK_EQ_INT(rupx_text_encode(env, len, text, sizeof text), RUPX_OK);
    printf("worst-case payment: %zu-byte envelope, %zu text characters\n", len, strlen(text));
    snprintf(path, sizeof path, "%s/rupx_qr_%d.svg", getenv("TMPDIR") ? getenv("TMPDIR") : ".", (int)getpid());
    RUPX_CHECK_EQ_INT(rupx_qr_svg(text, path, &version), RUPX_OK);
    unlink(path);
    printf("QR version %d (ECC M)\n", version);
    RUPX_CHECK(version >= 1 && version <= RUPX_QR_MAX_VERSION);
    RUPX_CHECK_EQ_INT(rupx_text_decode(text, back, sizeof back), (long)len);
    RUPX_CHECK(memcmp(back, env, len) == 0);
}

RUPX_TEST(test_fountain_1mb) {
    const size_t len = 1000000;
    uint8_t *data = malloc(len);
    rupx_fountain_decoder *d = rupx_fountain_new();
    rupx_fountain_frame f;
    uint64_t r = 88172645463325252ULL;
    uint32_t seq;
    size_t i, k = (len + RUPX_FOUNTAIN_BLOCK - 1) / RUPX_FOUNTAIN_BLOCK, out_len, sent = 0;
    int done = 0;
    const uint8_t *out;
    for (i = 0; i < len; i++) data[i] = (uint8_t)(i * 2654435761u >> 13);
    for (seq = 0; !done && seq < 4 * k; seq++) {
        r ^= r << 13; r ^= r >> 7; r ^= r << 17;
        if (r % 5 == 0) continue; /* 20% of frames never seen */
        rupx_fountain_frame_make(data, len, seq, &f);
        done = rupx_fountain_add(d, f.buf, f.len);
        sent++;
    }
    out = rupx_fountain_data(d, &out_len);
    printf("1 MB block: %zu source blocks, decoded from %zu received frames (%.2fx)\n", k, sent, (double)sent / (double)k);
    RUPX_CHECK(done && out && out_len == len && memcmp(out, data, len) == 0);
    {
        char text[400];
        rupx_fountain_frame_make(data, len, 12345, &f);
        RUPX_CHECK_EQ_INT(rupx_text_encode(f.buf, f.len, text, sizeof text), RUPX_OK);
        RUPX_CHECK(strlen(text) <= 311); /* each frame fits a version-10 ECC-M QR */
    }
    rupx_fountain_free(d);
    free(data);
}

int main(void) {
    RUPX_RUN(test_base45_rfc9285);
    RUPX_RUN(test_payment_fits_one_qr);
    RUPX_RUN(test_fountain_1mb);
    return RUPX_TEST_RESULT();
}
