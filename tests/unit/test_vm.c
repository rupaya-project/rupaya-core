/* T027: SPEC.md §3 against tests/vectors/script_*.hex, plus limits not reachable via vectors. */
#include "rupx/encoding.h"
#include "rupx/error.h"
#include "rupx/vm.h"
#include "rupx_test.h"
#include "vectors.h"

static rupx_vm_workspace ws;

typedef struct {
    int total, ok, err;
} counts;

static int check_script(const rupx_vector *v, void *p) {
    counts *c = p;
    rupx_reader r;
    rupx_vm_ctx ctx;
    uint64_t locktime, sequence;
    uint8_t sighash[32];
    int err;
    rupx_reader_init(&r, v->input, v->input_len);
    rupx_read_varint(&r, &locktime);
    rupx_read_varint(&r, &sequence);
    rupx_read_raw(&r, sighash, 32);
    if (r.err) { rupx_test_failures++; return 0; }
    ctx.sighash = sighash;
    ctx.locktime = locktime;
    ctx.sequence = (uint32_t)sequence;
    err = rupx_vm_run(&ws, &ctx, v->input + r.pos, rupx_reader_remaining(&r));
    c->total++;
    if (v->error ? strcmp(rupx_err_name(err), v->error) != 0 : err != RUPX_OK) {
        fprintf(stderr, "%s: expected %s got %s\n", v->name, v->error ? v->error : "OK",
                rupx_err_name(err));
        rupx_test_failures++;
    } else {
        if (v->error) c->err++; else c->ok++;
    }
    rupx_test_checks++;
    return 0;
}

RUPX_TEST(test_script_vectors) {
    static const char *const groups[] = {"push", "flow", "stack", "compare", "arith", "crypto", "time"};
    counts c = {0, 0, 0};
    size_t i;
    char path[512];
    for (i = 0; i < sizeof groups / sizeof groups[0]; i++) {
        snprintf(path, sizeof path, "%s/script_%s.hex", RUPX_VECTOR_DIR, groups[i]);
        RUPX_CHECK(rupx_vectors_load(path, check_script, &c) > 0);
    }
    printf("script vectors: %d total, %d valid, %d rejected as expected\n", c.total, c.ok, c.err);
    RUPX_CHECK_EQ_INT(c.total, 105);
    RUPX_CHECK_EQ_INT(c.ok + c.err, c.total);
}

RUPX_TEST(test_numbers) {
    static const struct { int64_t v; const char *hex; } cases[] = {
        {0, ""}, {1, "01"}, {-1, "81"}, {127, "7f"}, {128, "8000"}, {-128, "8080"},
        {255, "ff00"}, {256, "0001"}, {INT64_MAX, "ffffffffffffff7f"}, {-INT64_MAX, "ffffffffffffffff"},
    };
    size_t i;
    for (i = 0; i < sizeof cases / sizeof cases[0]; i++) {
        uint8_t enc[9], want[9];
        int64_t back = 0;
        size_t n = rupx_num_encode(cases[i].v, enc);
        long wn = rupx_hex_decode(cases[i].hex, strlen(cases[i].hex), want, sizeof want);
        RUPX_CHECK_EQ_INT((long)n, wn);
        RUPX_CHECK(n == (size_t)wn && memcmp(enc, want, n) == 0);
        RUPX_CHECK_EQ_INT(rupx_num_decode(enc, n, &back), RUPX_OK);
        RUPX_CHECK(back == cases[i].v);
    }
}

/* SCRIPT_SIZE cannot appear in vectors (witness items are capped at 10,000 by §2.1). */
RUPX_TEST(test_script_size_limit) {
    static uint8_t witness[RUPX_VM_MAX_SCRIPT + 16];
    rupx_writer w;
    rupx_vm_ctx ctx;
    uint8_t sighash[32] = {0};
    static uint8_t script[RUPX_VM_MAX_SCRIPT + 1];
    memset(script, 0x51, sizeof script); /* OP_1 ... */
    ctx.sighash = sighash; ctx.locktime = 0; ctx.sequence = 0;
    rupx_writer_init(&w, witness, sizeof witness);
    rupx_write_varint(&w, 1);
    rupx_write_bytes(&w, script, sizeof script);
    RUPX_CHECK_EQ_INT(rupx_vm_run(&ws, &ctx, witness, w.len), RUPX_ERR_SCRIPT_SIZE);
}

/* Malformed witness serialization is rejected, never read out of bounds. */
RUPX_TEST(test_malformed_witness) {
    static const uint8_t bad[] = {0x02, 0x05, 0x01};
    static const uint8_t none[] = {0x00};
    rupx_vm_ctx ctx;
    uint8_t sighash[32] = {0};
    ctx.sighash = sighash; ctx.locktime = 0; ctx.sequence = 0;
    RUPX_CHECK_EQ_INT(rupx_vm_run(&ws, &ctx, bad, sizeof bad), RUPX_ERR_TRUNCATED);
    /* No items means no script: a PAY_SCRIPT spend must reveal one. */
    RUPX_CHECK_EQ_INT(rupx_vm_run(&ws, &ctx, none, sizeof none), RUPX_ERR_SCRIPT_SIZE);
}

int main(void) {
    RUPX_RUN(test_script_vectors);
    RUPX_RUN(test_numbers);
    RUPX_RUN(test_script_size_limit);
    RUPX_RUN(test_malformed_witness);
    return RUPX_TEST_RESULT();
}
