/* T030: SPEC.md §2.1–§2.3 against tests/vectors/tx.hex. */
#include "rupx/error.h"
#include "rupx/tx.h"
#include "rupx_test.h"
#include "vectors.h"

static rupx_txin ins[RUPX_MAX_TX_IO];
static rupx_txout outs[RUPX_MAX_TX_IO];

static int check_tx(const rupx_vector *v, void *ctx) {
    rupx_tx tx;
    int err = rupx_tx_parse(&tx, v->input, v->input_len, ins, RUPX_MAX_TX_IO, outs, RUPX_MAX_TX_IO);
    int *count = ctx;
    (*count)++;
    if (v->error) {
        if (strcmp(rupx_err_name(err), v->error) != 0) {
            fprintf(stderr, "%s: expected ERR:%s got %s\n", v->name, v->error, rupx_err_name(err));
            rupx_test_failures++;
        }
        rupx_test_checks++;
        return 0;
    }
    if (err != RUPX_OK) {
        fprintf(stderr, "%s: unexpected %s\n", v->name, rupx_err_name(err));
        rupx_test_failures++;
        return 0;
    }
    {
        uint8_t id[32], wid[32];
        rupx_txid(&tx, id);
        rupx_wtxid(&tx, wid);
        RUPX_CHECK_EQ_INT(v->expected_len, 64);
        if (memcmp(id, v->expected, 32) != 0 || memcmp(wid, v->expected + 32, 32) != 0) {
            fprintf(stderr, "%s: txid/wtxid mismatch\n", v->name);
            rupx_test_failures++;
        }
        RUPX_CHECK_EQ_INT(tx.len, v->input_len);
        RUPX_CHECK_EQ_INT(tx.is_coinbase, strncmp(v->name, "coinbase", 8) == 0);
    }
    return 0;
}

RUPX_TEST(test_tx_vectors) {
    int n = 0;
    RUPX_CHECK_EQ_INT(rupx_vectors_load(RUPX_VECTOR_DIR "/tx.hex", check_tx, &n), 27);
    RUPX_CHECK_EQ_INT(n, 27);
}

/* A signature change moves the wtxid but never the txid (no malleability, FR-015). */
static int collect_ids(const rupx_vector *v, void *ctx) {
    uint8_t (*ids)[64] = ctx;
    if (strcmp(v->name, "standard_1in_2out") == 0) memcpy(ids[0], v->expected, 64);
    if (strcmp(v->name, "same_tx_other_signature") == 0) memcpy(ids[1], v->expected, 64);
    return 0;
}

RUPX_TEST(test_txid_ignores_signature) {
    uint8_t ids[2][64];
    memset(ids, 0, sizeof ids);
    rupx_vectors_load(RUPX_VECTOR_DIR "/tx.hex", collect_ids, ids);
    RUPX_CHECK(memcmp(ids[0], ids[1], 32) == 0);
    RUPX_CHECK(memcmp(ids[0] + 32, ids[1] + 32, 32) != 0);
}

/* Fields and witness items are reachable; capacity limit is reported distinctly. */
static int check_fields(const rupx_vector *v, void *ctx) {
    rupx_tx tx;
    rupx_txin small_in[1];
    const uint8_t *item;
    size_t item_len;
    (void)ctx;
    if (strcmp(v->name, "multi_input") != 0) return 0;
    RUPX_CHECK_EQ_INT(rupx_tx_parse(&tx, v->input, v->input_len, ins, RUPX_MAX_TX_IO, outs, RUPX_MAX_TX_IO), RUPX_OK);
    RUPX_CHECK_EQ_INT(tx.n_in, 2);
    RUPX_CHECK_EQ_INT(tx.in[1].prev_index, 300);
    RUPX_CHECK_EQ_INT(tx.in[1].sequence, 0x400010);
    RUPX_CHECK_EQ_INT(tx.in[1].n_items, 2);
    RUPX_CHECK_EQ_INT(rupx_tx_witness_item(&tx, 1, 1, &item, &item_len), RUPX_OK);
    RUPX_CHECK(item_len == 6 && memcmp(item, "script", 6) == 0);
    RUPX_CHECK_EQ_INT(rupx_tx_witness_item(&tx, 1, 2, &item, &item_len), RUPX_ERR_RANGE);
    RUPX_CHECK_EQ_INT(rupx_tx_parse(&tx, v->input, v->input_len, small_in, 1, outs, RUPX_MAX_TX_IO),
                      RUPX_ERR_CAPACITY);
    return 1;
}

RUPX_TEST(test_fields_and_capacity) {
    rupx_vectors_load(RUPX_VECTOR_DIR "/tx.hex", check_fields, NULL);
}

/* FR-014: a standard 1-in/2-out PAY_KEY payment is at most 200 bytes, even with worst-case
 * varints (maximum amounts, 5-byte sequence): 190 bytes. Wallets use sequence 0 (1 byte). */
RUPX_TEST(test_standard_payment_size) {
    uint8_t buf[256], key[32], txid_in[32], sig[64];
    rupx_writer w;
    rupx_txout o;
    rupx_tx tx;
    memset(key, 0x11, 32);
    memset(txid_in, 0x22, 32);
    memset(sig, 0x33, 64);
    rupx_writer_init(&w, buf, sizeof buf);
    rupx_write_varint(&w, 1);
    rupx_write_varint(&w, 1);
    rupx_write_raw(&w, txid_in, 32);
    rupx_write_varint(&w, 1);
    rupx_write_varint(&w, 0xFFFFFFFFu); /* worst-case sequence: 5 bytes */
    rupx_write_varint(&w, 2);
    o.type = RUPX_PAY_KEY; o.payload = key; o.payload_len = 32;
    o.amount = RUPX_MAX_SUPPLY; rupx_write_txout(&w, &o);    /* worst-case amounts */
    o.amount = RUPX_MAX_SUPPLY; rupx_write_txout(&w, &o);
    rupx_write_varint(&w, 0);
    rupx_write_varint(&w, 1);
    rupx_write_bytes(&w, sig, 64);
    RUPX_CHECK_EQ_INT(w.err, RUPX_OK);
    RUPX_CHECK_EQ_INT(rupx_tx_parse(&tx, buf, w.len, ins, RUPX_MAX_TX_IO, outs, RUPX_MAX_TX_IO), RUPX_OK);
    printf("standard payment, worst-case varints: %zu bytes\n", w.len);
    RUPX_CHECK(w.len <= 200);
}

RUPX_TEST(test_tx_too_large) { /* SPEC.md §2.1: checked before parsing, so no vector carries 1 MB */
    static uint8_t big[RUPX_MAX_TX_SIZE + 1];
    static rupx_txin in[4];
    static rupx_txout out[4];
    rupx_tx tx;
    RUPX_CHECK_EQ_INT(rupx_tx_parse(&tx, big, sizeof big, in, 4, out, 4), RUPX_ERR_TX_TOO_LARGE);
}

int main(void) {
    RUPX_RUN(test_tx_vectors);
    RUPX_RUN(test_txid_ignores_signature);
    RUPX_RUN(test_fields_and_capacity);
    RUPX_RUN(test_standard_payment_size);
    RUPX_RUN(test_tx_too_large);
    return RUPX_TEST_RESULT();
}
