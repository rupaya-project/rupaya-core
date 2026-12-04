/* T034: SPEC.md §2.8 against tests/vectors/tx_validate.hex.
 * Coins come from the vector; MTP(h) = 1,700,000,000 + 120·h, matching the generator. */
#include "rupx/error.h"
#include "rupx/tx_validate.h"
#include "rupx_test.h"
#include "vectors.h"

#define MAXIO 8

typedef struct {
    rupx_tx *tx;
    rupx_coin coins[MAXIO];
    int present[MAXIO];
} fake_view;

static int get_coin(void *p, const uint8_t txid[32], uint32_t index, rupx_coin *out) {
    fake_view *v = p;
    size_t i;
    for (i = 0; i < v->tx->n_in; i++)
        if (memcmp(v->tx->in[i].prev_txid, txid, 32) == 0 && v->tx->in[i].prev_index == index) {
            if (!v->present[i]) return 0;
            *out = v->coins[i];
            return 1;
        }
    return 0;
}

static uint64_t mtp(void *p, uint32_t height) {
    (void)p;
    return 1700000000u + 120u * (uint64_t)height;
}

static rupx_txin ins[MAXIO];
static rupx_txout outs[MAXIO], spent[MAXIO];
static rupx_coin coin_buf[MAXIO];
static rupx_vm_workspace ws;

static int check(const rupx_vector *v, void *p) {
    int *count = p;
    rupx_reader r;
    rupx_tx tx;
    fake_view fv;
    rupx_utxo_view view;
    const uint8_t *raw;
    size_t raw_len, i;
    uint64_t height, fee = 0;
    int err;

    rupx_reader_init(&r, v->input, v->input_len);
    rupx_read_bytes(&r, RUPX_MAX_TX_SIZE, &raw, &raw_len);
    if (r.err || rupx_tx_parse(&tx, raw, raw_len, ins, MAXIO, outs, MAXIO) != RUPX_OK) {
        fprintf(stderr, "%s: bad vector framing\n", v->name);
        rupx_test_failures++;
        return 0;
    }
    memset(&fv, 0, sizeof fv);
    fv.tx = &tx;
    for (i = 0; i < tx.n_in; i++) {
        uint8_t present = 0;
        rupx_read_u8(&r, &present);
        fv.present[i] = present;
        if (present) {
            rupx_txout o;
            uint64_t ch;
            uint8_t cb;
            rupx_read_txout(&r, &o);
            rupx_read_varint(&r, &ch);
            rupx_read_u8(&r, &cb);
            fv.coins[i].amount = o.amount;
            fv.coins[i].type = o.type;
            memcpy(fv.coins[i].payload, o.payload, o.payload_len);
            fv.coins[i].payload_len = o.payload_len;
            fv.coins[i].height = (uint32_t)ch;
            fv.coins[i].is_coinbase = cb;
        }
    }
    rupx_read_varint(&r, &height);
    if (r.err || rupx_reader_remaining(&r)) {
        fprintf(stderr, "%s: bad vector framing\n", v->name);
        rupx_test_failures++;
        return 0;
    }
    view.get_coin = get_coin;
    view.mtp = mtp;
    view.ctx = &fv;
    err = rupx_tx_validate(&tx, &view, (uint32_t)height, coin_buf, spent, &ws, &fee);
    (*count)++;
    rupx_test_checks++;
    if (v->error) {
        if (strcmp(rupx_err_name(err), v->error) != 0) {
            fprintf(stderr, "%s: expected ERR:%s got %s\n", v->name, v->error, rupx_err_name(err));
            rupx_test_failures++;
        }
    } else {
        uint64_t want = 0;
        for (i = 8; i-- > 0;) want = want << 8 | v->expected[i];
        if (err != RUPX_OK || fee != want) {
            fprintf(stderr, "%s: expected fee %llu got %s fee %llu\n", v->name,
                    (unsigned long long)want, rupx_err_name(err), (unsigned long long)fee);
            rupx_test_failures++;
        }
    }
    return 0;
}

RUPX_TEST(test_tx_validate_vectors) {
    int n = 0;
    RUPX_CHECK_EQ_INT(rupx_vectors_load(RUPX_VECTOR_DIR "/tx_validate.hex", check, &n), 40);
    RUPX_CHECK_EQ_INT(n, 40);
}

int main(void) {
    RUPX_RUN(test_tx_validate_vectors);
    return RUPX_TEST_RESULT();
}
