/* T022: SPEC.md §1.4 against tests/vectors/hash.hex, plus streaming equals one-shot. */
#include "rupx/hash.h"
#include "rupx_test.h"
#include "vectors.h"

static int check_hash(const rupx_vector *v, void *ctx) {
    uint8_t out[32];
    char fn[64], tag[64];
    const char *rest;
    (void)ctx;
    rest = strchr(v->name, ':');
    if (!rest || (size_t)(rest - v->name) >= sizeof fn) { rupx_test_failures++; return 0; }
    memcpy(fn, v->name, (size_t)(rest - v->name));
    fn[rest - v->name] = '\0';
    if (strcmp(fn, "sha256") == 0) {
        rupx_sha256(v->input, v->input_len, out);
    } else if (strcmp(fn, "sha256d") == 0) {
        rupx_sha256d(v->input, v->input_len, out);
    } else if (strcmp(fn, "tagged") == 0) {
        const char *end = strrchr(v->name, ':');
        size_t tl = (size_t)(end - rest - 1);
        if (tl >= sizeof tag) { rupx_test_failures++; return 0; }
        memcpy(tag, rest + 1, tl);
        tag[tl] = '\0';
        rupx_tagged_hash(tag, v->input, v->input_len, out);
    } else {
        fprintf(stderr, "unknown hash fn in %s\n", v->name);
        rupx_test_failures++;
        return 0;
    }
    RUPX_CHECK_EQ_INT(v->expected_len, 32);
    if (memcmp(out, v->expected, 32) != 0) {
        fprintf(stderr, "%s: digest mismatch\n", v->name);
        rupx_test_failures++;
    }
    rupx_test_checks++;
    return 0;
}

RUPX_TEST(test_hash_vectors) {
    RUPX_CHECK_EQ_INT(rupx_vectors_load(RUPX_VECTOR_DIR "/hash.hex", check_hash, NULL), 24);
}

RUPX_TEST(test_streaming_matches_oneshot) {
    uint8_t data[200], a[32], b[32];
    rupx_sha256_ctx h;
    size_t i;
    for (i = 0; i < sizeof data; i++) data[i] = (uint8_t)i;
    rupx_tagged_hash("RUPX/tx", data, sizeof data, a);
    rupx_sha256_init_tagged(&h, "RUPX/tx");
    rupx_sha256_write(&h, data, 7);
    rupx_sha256_write(&h, data + 7, 100);
    rupx_sha256_write(&h, data + 107, sizeof data - 107);
    rupx_sha256_final(&h, b);
    RUPX_CHECK_EQ_BYTES(a, b, 32);
}

int main(void) {
    RUPX_RUN(test_hash_vectors);
    RUPX_RUN(test_streaming_matches_oneshot);
    return RUPX_TEST_RESULT();
}
