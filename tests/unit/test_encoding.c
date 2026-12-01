/* T021: SPEC.md §1.2–§1.3 against tests/vectors/encoding.hex, plus reader/writer bounds. */
#include "rupx/encoding.h"
#include "rupx_test.h"
#include "vectors.h"

static int check_varint(const rupx_vector *v, void *ctx) {
    rupx_reader r;
    uint64_t got = 0; /* stays 0 if the decoder fails */
    int err;
    (void)ctx;
    rupx_reader_init(&r, v->input, v->input_len);
    err = rupx_read_varint(&r, &got);
    if (v->error) {
        if (strcmp(rupx_err_name(err), v->error) != 0) {
            fprintf(stderr, "%s: expected ERR:%s got %s\n", v->name, v->error, rupx_err_name(err));
            rupx_test_failures++;
        }
    } else {
        uint8_t le[8], enc[RUPX_VARINT_MAX_LEN];
        rupx_writer w;
        int i;
        for (i = 0; i < 8; i++) le[i] = (uint8_t)(got >> (8 * i));
        RUPX_CHECK_EQ_INT(err, RUPX_OK);
        RUPX_CHECK_EQ_BYTES(le, v->expected, 8);
        RUPX_CHECK_EQ_INT(r.pos, v->input_len); /* consumed exactly */
        /* Round trip: the encoding of a valid value is unique, so it must equal the input. */
        rupx_writer_init(&w, enc, sizeof enc);
        RUPX_CHECK_EQ_INT(rupx_write_varint(&w, got), RUPX_OK);
        RUPX_CHECK_EQ_INT(w.len, v->input_len);
        RUPX_CHECK_EQ_INT(rupx_varint_size(got), v->input_len);
        RUPX_CHECK_EQ_BYTES(enc, v->input, v->input_len);
    }
    rupx_test_checks++;
    return 0;
}

RUPX_TEST(test_varint_vectors) {
    RUPX_CHECK_EQ_INT(rupx_vectors_load(RUPX_VECTOR_DIR "/encoding.hex", check_varint, NULL), 25);
}

RUPX_TEST(test_fixed_ints_and_bounds) {
    static const uint8_t buf[] = {0x01, 0x02, 0x03, 0x04, 0x05, 0x06, 0x07, 0x08, 0x09, 0x0a, 0x0b, 0x0c, 0x0d};
    rupx_reader r;
    uint8_t b;
    uint32_t u32;
    uint64_t u64;
    rupx_reader_init(&r, buf, sizeof buf);
    RUPX_CHECK_EQ_INT(rupx_read_u8(&r, &b), RUPX_OK);
    RUPX_CHECK_EQ_INT(b, 0x01);
    RUPX_CHECK_EQ_INT(rupx_read_u32(&r, &u32), RUPX_OK);
    RUPX_CHECK_EQ_INT(u32, 0x05040302);
    RUPX_CHECK_EQ_INT(rupx_read_u64(&r, &u64), RUPX_OK);
    RUPX_CHECK(u64 == 0x0d0c0b0a09080706ULL);
    RUPX_CHECK_EQ_INT(rupx_reader_remaining(&r), 0);
    RUPX_CHECK_EQ_INT(rupx_read_u8(&r, &b), RUPX_ERR_TRUNCATED);
    /* Errors stick. */
    RUPX_CHECK_EQ_INT(rupx_read_u8(&r, &b), RUPX_ERR_TRUNCATED);
}

RUPX_TEST(test_bytes_limits) {
    static const uint8_t ok[] = {0x03, 'a', 'b', 'c'};
    static const uint8_t short_data[] = {0x05, 'a', 'b'};
    const uint8_t *p = NULL;
    size_t n = 0;
    rupx_reader r;
    rupx_reader_init(&r, ok, sizeof ok);
    RUPX_CHECK_EQ_INT(rupx_read_bytes(&r, 3, &p, &n), RUPX_OK);
    RUPX_CHECK_EQ_INT(n, 3);
    RUPX_CHECK(p != NULL && n == 3 && memcmp(p, "abc", 3) == 0);
    rupx_reader_init(&r, ok, sizeof ok);
    RUPX_CHECK_EQ_INT(rupx_read_bytes(&r, 2, &p, &n), RUPX_ERR_TOO_LONG);
    rupx_reader_init(&r, short_data, sizeof short_data);
    RUPX_CHECK_EQ_INT(rupx_read_bytes(&r, 10, &p, &n), RUPX_ERR_TRUNCATED);
}

RUPX_TEST(test_writer_overflow) {
    uint8_t buf[3];
    rupx_writer w;
    rupx_writer_init(&w, buf, sizeof buf);
    RUPX_CHECK_EQ_INT(rupx_write_u8(&w, 1), RUPX_OK);
    RUPX_CHECK_EQ_INT(rupx_write_u32(&w, 2), RUPX_ERR_BUFFER_FULL);
    RUPX_CHECK_EQ_INT(w.len, 1);
    RUPX_CHECK_EQ_INT(rupx_write_u8(&w, 1), RUPX_ERR_BUFFER_FULL);
}

int main(void) {
    RUPX_RUN(test_varint_vectors);
    RUPX_RUN(test_fixed_ints_and_bounds);
    RUPX_RUN(test_bytes_limits);
    RUPX_RUN(test_writer_overflow);
    return RUPX_TEST_RESULT();
}
