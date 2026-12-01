/* T125: SPEC.md §8 version-bits deployments, against tests/vectors/versionbits.hex. */
#include "rupx/encoding.h"
#include "rupx/versionbits.h"
#include "rupx_test.h"
#include "vectors.h"

#define MAXP 8

typedef struct {
    unsigned bit, n;
    uint16_t c[MAXP][3];
} history;

/* Same construction as gen_vectors.vb_version. */
static uint32_t version_at(void *p, uint32_t x) {
    const history *hi = p;
    uint32_t k = x / RUPX_VB_WINDOW, i = x % RUPX_VB_WINDOW;
    if (k >= hi->n) return 1;
    if (i < hi->c[k][0]) return 0x20000000u | 1u << hi->bit;
    i -= hi->c[k][0];
    if (i < hi->c[k][1]) return 0x40000000u | 1u << hi->bit;
    i -= hi->c[k][1];
    if (i < hi->c[k][2]) return 0x20000000u | 1u << (hi->bit + 1) % 29;
    return 1;
}

static int check(const rupx_vector *v, void *p) {
    rupx_reader r;
    rupx_deployment d;
    history hi;
    uint8_t n;
    unsigned k, j;
    int *count = p;
    rupx_reader_init(&r, v->input, v->input_len);
    rupx_read_u8(&r, &d.bit);
    rupx_read_u32(&r, &d.start);
    rupx_read_u32(&r, &d.timeout);
    rupx_read_u8(&r, &n);
    RUPX_CHECK(n <= MAXP && v->expected_len == (size_t)n + 1);
    hi.bit = d.bit;
    hi.n = n;
    for (k = 0; k < n; k++)
        for (j = 0; j < 3; j++) { /* u16 LE */
            uint8_t b[2];
            rupx_read_raw(&r, b, 2);
            hi.c[k][j] = (uint16_t)(b[0] | b[1] << 8);
        }
    for (k = 0; k <= n; k++) {
        /* first and last block of each period agree */
        uint32_t lo = k * RUPX_VB_WINDOW, hiw = lo + RUPX_VB_WINDOW - 1;
        if ((int)rupx_vb_state_at(&d, lo, version_at, &hi) != v->expected[k] ||
            (int)rupx_vb_state_at(&d, hiw, version_at, &hi) != v->expected[k]) {
            fprintf(stderr, "  %s: period %u\n", v->name, k);
            RUPX_CHECK(0);
        }
    }
    (*count)++;
    return 0;
}

RUPX_TEST(test_versionbits_vectors) {
    int n = 0;
    RUPX_CHECK_EQ_INT(rupx_vectors_load(RUPX_VECTOR_DIR "/versionbits.hex", check, &n), 13);
}

RUPX_TEST(test_signals) {
    RUPX_CHECK(rupx_vb_signals(0x20000001u, 0));
    RUPX_CHECK(rupx_vb_signals(0x30000000u, 28));
    RUPX_CHECK(!rupx_vb_signals(0x20000000u, 0)); /* bit clear */
    RUPX_CHECK(!rupx_vb_signals(0x00000001u, 0)); /* v1 miners: top bits 000 */
    RUPX_CHECK(!rupx_vb_signals(0x60000001u, 0)); /* top bits 011 */
    RUPX_CHECK(!rupx_vb_signals(0x20000000u, 29)); /* bit 29 is part of the 001 marker */
}

int main(void) {
    RUPX_RUN(test_versionbits_vectors);
    RUPX_RUN(test_signals);
    return RUPX_TEST_RESULT();
}
