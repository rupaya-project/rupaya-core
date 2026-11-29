/* T038: SPEC.md §5.1 issuance and §5.4 seed heights against tests/vectors/subsidy.hex. */
#include "rupx/consensus.h"
#include "rupx/encoding.h"
#include "rupx_test.h"
#include "vectors.h"

static uint64_t le64(const uint8_t *p) {
    uint64_t v = 0;
    int i;
    for (i = 7; i >= 0; i--) v = v << 8 | p[i];
    return v;
}

static int check(const rupx_vector *v, void *p) {
    rupx_reader r;
    uint64_t h;
    int *n = p;
    rupx_reader_init(&r, v->input, v->input_len);
    rupx_read_varint(&r, &h);
    if (strncmp(v->name, "seed_", 5) == 0)
        RUPX_CHECK(rupx_seed_height((uint32_t)h) == le64(v->expected));
    else
        RUPX_CHECK(rupx_subsidy(h) == le64(v->expected));
    (*n)++;
    return 0;
}

RUPX_TEST(test_subsidy_vectors) {
    int n = 0;
    RUPX_CHECK_EQ_INT(rupx_vectors_load(RUPX_VECTOR_DIR "/subsidy.hex", check, &n), 20);
}

RUPX_TEST(test_schedule_constants) {
    RUPX_CHECK(rupx_subsidy(1) == 19025875190ULL);
    RUPX_CHECK(rupx_subsidy(525600) == 19025875190ULL + 136000ULL);
    RUPX_CHECK(rupx_subsidy(0) == 0 && rupx_subsidy(525601) == 0);
}

int main(void) {
    RUPX_RUN(test_subsidy_vectors);
    RUPX_RUN(test_schedule_constants);
    return RUPX_TEST_RESULT();
}
