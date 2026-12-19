/* T051: chain state on regtest — mining, persistence across restarts, spending a mature coinbase,
 * rejecting an over-paying coinbase and an in-block double spend, and a reorganisation. */
#define _POSIX_C_SOURCE 200809L
#include "chainstate.h"
#include "miner.h"
#include "rupx/error.h"
#include "rupx/schnorr.h"
#include "rupx/tx.h"
#include "rupx_test.h"

#include <stdlib.h>
#include <unistd.h>

static char dir_a[256], dir_b[256];
static uint8_t blk[RUPX_MAX_BLOCK_SIZE];
static uint8_t sk[32], pk[32];

/* Mine one block on cs's tip with the given extra transactions. */
static int mine(rupx_chainstate *cs, const uint8_t *payout, const uint8_t *const *txs, const size_t *lens,
                size_t n, uint64_t fees, size_t *len_out) {
    rupx_node_entry *tip = rupx_cs_tip(cs), *e;
    uint8_t key[32];
    size_t len;
    int err;
    if ((err = rupx_template_build(cs, payout, txs, lens, n, fees, blk, sizeof blk, &len))) return err;
    rupx_cs_seed_key(tip, tip->ce.height + 1, key);
    if ((err = rupx_template_grind(key, blk, 1000))) return err;
    if (len_out) *len_out = len;
    return rupx_cs_accept_block(cs, blk, len, &e);
}

/* Spend output 0 of the coinbase at `height` (paying `fee`) to a fresh key. */
static size_t make_spend(rupx_chainstate *cs, uint32_t height, uint64_t fee, uint8_t *out, size_t cap) {
    rupx_node_entry *e = rupx_cs_at(cs, height);
    static uint8_t bbuf[RUPX_MAX_BLOCK_SIZE];
    static rupx_tx txs[4];
    static rupx_txin ins[8];
    static rupx_txout outs[8];
    rupx_block b;
    uint8_t cb_txid[32], dest[32], sig[64], pkx[32], sh[32];
    rupx_writer w;
    rupx_tx tx;
    rupx_txin tin;
    rupx_txout tout, spent;
    size_t len, sig_pos;
    rupx_cs_read_block(cs, e, bbuf, sizeof bbuf, &len);
    rupx_block_parse(&b, bbuf, len, txs, 4, ins, 8, outs, 8);
    rupx_txid(&b.txs[0], cb_txid);
    memset(dest, 0x77, 32);
    rupx_writer_init(&w, out, cap);
    rupx_write_varint(&w, 1);
    rupx_write_varint(&w, 1);
    rupx_write_raw(&w, cb_txid, 32);
    rupx_write_varint(&w, 0);
    rupx_write_varint(&w, 0);
    rupx_write_varint(&w, 1);
    rupx_write_varint(&w, b.txs[0].out[0].amount - fee);
    rupx_write_u8(&w, RUPX_PAY_KEY);
    rupx_write_raw(&w, dest, 32);
    rupx_write_varint(&w, 0);
    rupx_write_varint(&w, 1);
    sig_pos = w.len + 1;
    memset(sig, 0, 64);
    rupx_write_bytes(&w, sig, 64);
    rupx_tx_parse(&tx, out, w.len, &tin, 1, &tout, 1);
    spent = b.txs[0].out[0];
    rupx_sighash(&tx, &spent, 0, sh);
    rupx_schnorr_sign(sig, pkx, sh, sk, NULL);
    memcpy(out + sig_pos, sig, 64);
    return w.len;
}

RUPX_TEST(test_mine_persist_spend) {
    rupx_chainstate cs;
    uint8_t tx1[256], tx2[256], tip_hash[32];
    const uint8_t *txs[2];
    size_t lens[2], i;
    uint64_t coins;
    RUPX_CHECK_EQ_INT(rupx_cs_open(&cs, RUPX_NET_REGTEST, dir_a), RUPX_OK);
    RUPX_CHECK_EQ_INT(cs.tip_height, 0);
    for (i = 0; i < 181; i++) RUPX_CHECK_EQ_INT(mine(&cs, pk, NULL, NULL, 0, 0, NULL), RUPX_OK);
    RUPX_CHECK_EQ_INT(cs.tip_height, 181);
    RUPX_CHECK_EQ_INT(rupx_cs_coin_count(&cs), 181); /* one coinbase output per block */
    memcpy(tip_hash, rupx_cs_tip(&cs)->ce.hash, 32);
    rupx_cs_close(&cs);

    RUPX_CHECK_EQ_INT(rupx_cs_open(&cs, RUPX_NET_REGTEST, dir_a), RUPX_OK); /* restart */
    RUPX_CHECK_EQ_INT(cs.tip_height, 181);
    RUPX_CHECK(memcmp(rupx_cs_tip(&cs)->ce.hash, tip_hash, 32) == 0);

    /* Block 1's coinbase matures at height 1 + 180 = 181; the spending block is at 182. */
    lens[0] = make_spend(&cs, 1, 1000, tx1, sizeof tx1);
    txs[0] = tx1;
    RUPX_CHECK_EQ_INT(mine(&cs, pk, txs, lens, 1, 1000, NULL), RUPX_OK);
    RUPX_CHECK_EQ_INT(cs.tip_height, 182);
    coins = rupx_cs_coin_count(&cs);
    RUPX_CHECK_EQ_INT(coins, 181 - 1 + 1 + 1); /* spent one, created one, plus the new coinbase */

    /* Over-paying coinbase: claims 1 paisa more than subsidy + fees. */
    lens[0] = make_spend(&cs, 2, 500, tx1, sizeof tx1);
    RUPX_CHECK_EQ_INT(mine(&cs, pk, txs, lens, 1, 501, NULL), RUPX_ERR_BAD_COINBASE_AMOUNT);
    RUPX_CHECK_EQ_INT(cs.tip_height, 182);
    RUPX_CHECK_EQ_INT(rupx_cs_coin_count(&cs), coins); /* rolled back atomically */

    /* Double spend inside one block: the second spend of the same coin is rejected. */
    lens[1] = make_spend(&cs, 2, 600, tx2, sizeof tx2);
    txs[1] = tx2;
    RUPX_CHECK_EQ_INT(mine(&cs, pk, txs, lens, 2, 1100, NULL), RUPX_ERR_MISSING_INPUT);
    RUPX_CHECK_EQ_INT(cs.tip_height, 182);
    RUPX_CHECK_EQ_INT(mine(&cs, pk, txs, lens, 1, 500, NULL), RUPX_OK); /* the honest version */
    rupx_cs_close(&cs);
}

RUPX_TEST(test_reorg_to_more_work) {
    rupx_chainstate a, b;
    uint8_t other[32];
    static uint8_t blocks[6][RUPX_MAX_BLOCK_SIZE];
    size_t lens[6], i;
    rupx_node_entry *e;
    memset(other, 0x42, 32);
    RUPX_CHECK_EQ_INT(rupx_cs_open(&a, RUPX_NET_REGTEST, dir_b), RUPX_OK);
    {
        char d2[300];
        snprintf(d2, sizeof d2, "%s_b", dir_b);
        RUPX_CHECK_EQ_INT(rupx_cs_open(&b, RUPX_NET_REGTEST, d2), RUPX_OK);
    }
    for (i = 0; i < 3; i++) RUPX_CHECK_EQ_INT(mine(&a, pk, NULL, NULL, 0, 0, NULL), RUPX_OK);
    for (i = 0; i < 5; i++) {
        RUPX_CHECK_EQ_INT(mine(&b, other, NULL, NULL, 0, 0, &lens[i]), RUPX_OK);
        memcpy(blocks[i], blk, lens[i]);
    }
    /* Feed b's longer chain to a: it must reorganise onto it. */
    for (i = 0; i < 5; i++) RUPX_CHECK_EQ_INT(rupx_cs_accept_block(&a, blocks[i], lens[i], &e), RUPX_OK);
    RUPX_CHECK_EQ_INT(a.tip_height, 5);
    RUPX_CHECK(memcmp(rupx_cs_tip(&a)->ce.hash, rupx_cs_tip(&b)->ce.hash, 32) == 0);
    RUPX_CHECK_EQ_INT(rupx_cs_coin_count(&a), 5); /* a's own 3 coinbases were disconnected */
    rupx_cs_close(&a);
    rupx_cs_close(&b);
}

int main(void) {
    const char *tmp = getenv("TMPDIR") ? getenv("TMPDIR") : ".";
    uint8_t msg[32] = {0}, sig[64];
    char cmd[700];
    snprintf(dir_a, sizeof dir_a, "%s/rupx_cs_a_%d", tmp, (int)getpid());
    snprintf(dir_b, sizeof dir_b, "%s/rupx_cs_b_%d", tmp, (int)getpid());
    memset(sk, 0x01, 32);
    rupx_schnorr_sign(sig, pk, msg, sk, NULL);
    RUPX_RUN(test_mine_persist_spend);
    RUPX_RUN(test_reorg_to_more_work);
    if (snprintf(cmd, sizeof cmd, "rm -rf '%s' '%s' '%s_b'", dir_a, dir_b, dir_b) >= (int)sizeof cmd ||
        system(cmd) != 0)
        fprintf(stderr, "cleanup failed\n"); /* never run a cut-off rm -rf */
    return RUPX_TEST_RESULT();
}
