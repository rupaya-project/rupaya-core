/* T073: coinbase limits at every boundary of the schedule, without needing a chain:
 * reward +1 paisa rejected; any subsidy after 525,600 rejected; height mismatch rejected;
 * genesis has no spendable output and its coinbase can never be spent. */
#include "genesis.h"
#include "rupx/block.h"
#include "rupx/consensus.h"
#include "rupx/error.h"
#include "rupx/tx_validate.h"
#include "rupx_test.h"

static uint8_t blk[4096];
static rupx_tx txs[4];
static rupx_txin ins[8];
static rupx_txout outs[8];

/* A coinbase-only block at `height` paying `amount`, parsed into *b. */
static int make(uint32_t height, uint32_t claimed_height, uint64_t amount, rupx_block *b) {
    static const uint8_t prev[32] = {1}, key[32] = {2};
    rupx_header_fields hf = {1, prev, 1800000000u, 0x207fffff, 0};
    rupx_txout pay;
    size_t len;
    int err;
    (void)height;
    pay.amount = amount;
    pay.type = RUPX_PAY_KEY;
    pay.payload = key;
    pay.payload_len = 32;
    if ((err = rupx_block_assemble(&hf, claimed_height, &pay, 1, NULL, NULL, 0, blk, sizeof blk, &len))) return err;
    return rupx_block_parse(b, blk, len, txs, 4, ins, 8, outs, 8);
}

static int amount_ok(uint32_t height, uint64_t amount, uint64_t fees) {
    rupx_block b;
    if (make(height, height, amount, &b)) return -1;
    return rupx_block_check_coinbase_amount(&b, height, fees);
}

RUPX_TEST(test_reward_boundaries) {
    const uint64_t S = 19025875190ULL;
    RUPX_CHECK_EQ_INT(amount_ok(1, S, 0), RUPX_OK);
    RUPX_CHECK_EQ_INT(amount_ok(1, S + 1, 0), RUPX_ERR_BAD_COINBASE_AMOUNT);   /* +1 paisa */
    RUPX_CHECK_EQ_INT(amount_ok(1, S + 500, 500), RUPX_OK);                    /* fees count */
    RUPX_CHECK_EQ_INT(amount_ok(1, S + 501, 500), RUPX_ERR_BAD_COINBASE_AMOUNT);
    RUPX_CHECK_EQ_INT(amount_ok(525600, S + 136000, 0), RUPX_OK);              /* final mint block */
    RUPX_CHECK_EQ_INT(amount_ok(525600, S + 136001, 0), RUPX_ERR_BAD_COINBASE_AMOUNT);
    RUPX_CHECK_EQ_INT(amount_ok(525601, 1, 0), RUPX_ERR_BAD_COINBASE_AMOUNT);  /* no subsidy, ever */
    RUPX_CHECK_EQ_INT(amount_ok(525601, 0, 0), RUPX_OK);
    RUPX_CHECK_EQ_INT(amount_ok(4000000, 700, 700), RUPX_OK);                  /* fees only */
    RUPX_CHECK_EQ_INT(amount_ok(4000000, 701, 700), RUPX_ERR_BAD_COINBASE_AMOUNT);
}

RUPX_TEST(test_height_must_match) {
    rupx_block b;
    RUPX_CHECK_EQ_INT(make(10, 10, 1, &b), RUPX_OK);
    RUPX_CHECK_EQ_INT(rupx_block_check_coinbase_height(&b, 10), RUPX_OK);
    RUPX_CHECK_EQ_INT(rupx_block_check_coinbase_height(&b, 11), RUPX_ERR_BAD_COINBASE);
}

static int genesis_coin(void *ctx, const uint8_t txid[32], uint32_t index, rupx_coin *out) {
    (void)ctx; (void)txid; (void)index;
    memset(out, 0, sizeof *out);
    out->amount = 1000000;
    out->type = RUPX_PAY_KEY;
    out->payload_len = 32;
    out->height = 0;
    out->is_coinbase = 1;
    return 1; /* even a view that (wrongly) offers a genesis coin cannot get it spent */
}

static uint64_t no_mtp(void *ctx, uint32_t h) { (void)ctx; (void)h; return 0; }

RUPX_TEST(test_genesis_unspendable) {
    uint8_t g[512];
    size_t len, k;
    rupx_block b;
    int net;
    for (net = RUPX_NET_TESTNET; net <= RUPX_NET_REGTEST; net++) {
        RUPX_CHECK_EQ_INT(rupx_genesis_build((rupx_net)net, g, sizeof g, &len), RUPX_OK);
        RUPX_CHECK_EQ_INT(rupx_block_parse(&b, g, len, txs, 4, ins, 8, outs, 8), RUPX_OK);
        for (k = 0; k < b.txs[0].n_out; k++) {
            RUPX_CHECK(b.txs[0].out[k].type == RUPX_NULL_DATA); /* zero spendable outputs */
            RUPX_CHECK(b.txs[0].out[k].amount == 0);
        }
    }
    {
        uint8_t tx[160], prev[32] = {9}, sig[64] = {0};
        rupx_writer w;
        rupx_tx t;
        rupx_txin tin;
        rupx_txout tout;
        rupx_utxo_view view = {genesis_coin, no_mtp, NULL};
        rupx_coin coins[1];
        rupx_txout spent[1];
        static rupx_vm_workspace ws;
        uint64_t fee;
        uint8_t key[32] = {3};
        rupx_writer_init(&w, tx, sizeof tx);
        rupx_write_varint(&w, 1); rupx_write_varint(&w, 1); rupx_write_raw(&w, prev, 32);
        rupx_write_varint(&w, 0); rupx_write_varint(&w, 0); rupx_write_varint(&w, 1);
        rupx_write_varint(&w, 100); rupx_write_u8(&w, RUPX_PAY_KEY); rupx_write_raw(&w, key, 32);
        rupx_write_varint(&w, 0); rupx_write_varint(&w, 1); rupx_write_bytes(&w, sig, 64);
        RUPX_CHECK_EQ_INT(rupx_tx_parse(&t, tx, w.len, &tin, 1, &tout, 1), RUPX_OK);
        RUPX_CHECK_EQ_INT(rupx_tx_validate(&t, &view, 1000000, coins, spent, &ws, &fee), RUPX_ERR_MISSING_INPUT);
    }
}

int main(void) {
    RUPX_RUN(test_reward_boundaries);
    RUPX_RUN(test_height_must_match);
    RUPX_RUN(test_genesis_unspendable);
    return RUPX_TEST_RESULT();
}
