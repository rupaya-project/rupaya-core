/* T040: SPEC.md §5.2 compact targets / work and §5.3 LWMA-1 and MTP. */
#include "rupx/consensus.h"
#include "rupx/encoding.h"
#include "rupx/error.h"
#include "rupx_test.h"
#include "vectors.h"

static int check_compact(const rupx_vector *v, void *p) {
    rupx_reader r;
    uint32_t c;
    rupx_u256 t, w;
    int err, *n = p;
    rupx_reader_init(&r, v->input, v->input_len);
    rupx_read_u32(&r, &c);
    err = rupx_compact_decode(c, &t);
    (*n)++;
    if (v->error) {
        RUPX_CHECK_EQ_INT(err, RUPX_ERR_BAD_TARGET);
        return 0;
    }
    {
        uint8_t tb[32], wb[32];
        RUPX_CHECK_EQ_INT(err, RUPX_OK);
        rupx_u256_to_le(&t, tb);
        RUPX_CHECK_EQ_BYTES(tb, v->expected, 32);
        rupx_work(&t, &w);
        rupx_u256_to_le(&w, wb);
        RUPX_CHECK_EQ_BYTES(wb, v->expected + 32, 32);
        RUPX_CHECK(rupx_compact_encode(&t) == c);
    }
    return 0;
}

RUPX_TEST(test_compact_vectors) {
    int n = 0;
    RUPX_CHECK_EQ_INT(rupx_vectors_load(RUPX_VECTOR_DIR "/compact.hex", check_compact, &n), 14);
}

#define MAXH 256
static uint64_t ts[MAXH];
static uint32_t tg[MAXH];

static int check_lwma(const rupx_vector *v, void *p) {
    rupx_reader r;
    uint8_t net;
    uint64_t n_blocks, i;
    uint32_t got, want;
    int *n = p;
    rupx_reader_init(&r, v->input, v->input_len);
    rupx_read_u8(&r, &net);
    rupx_read_varint(&r, &n_blocks);
    if (n_blocks > MAXH) { rupx_test_failures++; return 0; }
    for (i = 0; i < n_blocks; i++) {
        rupx_read_u64(&r, &ts[i]);
        rupx_read_u32(&r, &tg[i]);
    }
    want = (uint32_t)v->expected[0] | (uint32_t)v->expected[1] << 8 | (uint32_t)v->expected[2] << 16 |
           (uint32_t)v->expected[3] << 24;
    got = rupx_lwma_next(ts, tg, (size_t)n_blocks, net == 0 ? RUPX_POW_LIMIT_MAINNET : RUPX_POW_LIMIT_REGTEST);
    if (got != want) {
        fprintf(stderr, "%s: next target %08x want %08x\n", v->name, got, want);
        rupx_test_failures++;
    }
    rupx_test_checks++;
    (*n)++;
    return 0;
}

RUPX_TEST(test_lwma_vectors) {
    int n = 0;
    RUPX_CHECK_EQ_INT(rupx_vectors_load(RUPX_VECTOR_DIR "/lwma.hex", check_lwma, &n), 9);
}

RUPX_TEST(test_mtp) {
    static const uint64_t t[] = {10, 50, 20, 40, 30, 60, 70, 15, 25, 35, 45, 55, 5};
    RUPX_CHECK(rupx_mtp(t, 0) == 10);          /* one block */
    RUPX_CHECK(rupx_mtp(t, 1) == 50);          /* sorted {10,50}: index 1 */
    RUPX_CHECK(rupx_mtp(t, 4) == 30);          /* {10,20,30,40,50} */
    RUPX_CHECK(rupx_mtp(t, 12) == 35);         /* heights 2..12: {5,15,20,25,30,35,40,45,55,60,70} */
}

int main(void) {
    RUPX_RUN(test_compact_vectors);
    RUPX_RUN(test_lwma_vectors);
    RUPX_RUN(test_mtp);
    return RUPX_TEST_RESULT();
}
