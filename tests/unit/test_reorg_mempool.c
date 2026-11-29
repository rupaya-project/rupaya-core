/* T097: after a reorganisation, still-valid transactions from disconnected blocks return to the
 * mempool; ones that conflict with the new chain do not. */
#define _POSIX_C_SOURCE 200809L
#include "mempool.h"
#include "miner.h"
#include "rupx/error.h"
#include "rupx/schnorr.h"
#include "rupx_test.h"

#include <stdlib.h>
#include <unistd.h>

static char dir_a[256], dir_b[256];
static uint8_t blk[RUPX_MAX_BLOCK_SIZE], sk[32], pk[32];
static rupx_chainstate a, b;
static rupx_mempool mpa;

static void on_conn(void *ctx, const rupx_block *bl) { rupx_mempool_block_connected(ctx, bl); }
static void on_disc(void *ctx, const rupx_block *bl) { rupx_mempool_block_disconnected(ctx, bl); }

/* Mine on cs; optionally copy the block into out/out_len. */
static int mine(rupx_chainstate *cs, const uint8_t *const *txs, const size_t *lens, size_t n, uint64_t fees,
                uint8_t *out, size_t *out_len) {
    rupx_node_entry *tip = rupx_cs_tip(cs), *e;
    uint8_t key[32];
    size_t len;
    int err;
    if ((err = rupx_template_build(cs, pk, txs, lens, n, fees, blk, sizeof blk, &len))) return err;
    rupx_cs_seed_key(tip, tip->ce.height + 1, key);
    if ((err = rupx_template_grind(key, blk, 1000))) return err;
    if (out) { memcpy(out, blk, len); *out_len = len; }
    return rupx_cs_accept_block(cs, blk, len, &e);
}

static void coinbase_txid(rupx_chainstate *cs, uint32_t h, uint8_t txid[32]) {
    static uint8_t buf[RUPX_MAX_BLOCK_SIZE];
    static rupx_tx t[2];
    static rupx_txin in[4];
    static rupx_txout out[4];
    rupx_block bl;
    size_t len;
    rupx_cs_read_block(cs, rupx_cs_at(cs, h), buf, sizeof buf, &len);
    rupx_block_parse(&bl, buf, len, t, 2, in, 4, out, 4);
    rupx_txid(&bl.txs[0], txid);
}

static size_t spend(const uint8_t prev[32], uint64_t fee, uint8_t *out) {
    rupx_writer w;
    rupx_tx tx;
    rupx_txin tin;
    rupx_txout tout, coin;
    uint8_t sig[64] = {0}, sh[32], pkx[32];
    size_t pos;
    const uint64_t reward = 19025875190ULL;
    rupx_writer_init(&w, out, 256);
    rupx_write_varint(&w, 1); rupx_write_varint(&w, 1); rupx_write_raw(&w, prev, 32);
    rupx_write_varint(&w, 0); rupx_write_varint(&w, 0); rupx_write_varint(&w, 1);
    rupx_write_varint(&w, reward - fee); rupx_write_u8(&w, RUPX_PAY_KEY); rupx_write_raw(&w, pk, 32);
    rupx_write_varint(&w, 0); rupx_write_varint(&w, 1);
    pos = w.len + 1;
    rupx_write_bytes(&w, sig, 64);
    rupx_tx_parse(&tx, out, w.len, &tin, 1, &tout, 1);
    coin.amount = reward; coin.type = RUPX_PAY_KEY; coin.payload = pk; coin.payload_len = 32;
    rupx_sighash(&tx, &coin, 0, sh);
    rupx_schnorr_sign(sig, pkx, sh, sk, NULL);
    memcpy(out + pos, sig, 64);
    return w.len;
}

/* Copy every block of a's active chain above `from` into b (they then share history). */
static void share(uint32_t from) {
    static uint8_t buf[RUPX_MAX_BLOCK_SIZE];
    rupx_node_entry *e;
    uint32_t h;
    size_t len;
    for (h = from + 1; h <= a.tip_height; h++) {
        rupx_cs_read_block(&a, rupx_cs_at(&a, h), buf, sizeof buf, &len);
        rupx_cs_accept_block(&b, buf, len, &e);
    }
}

RUPX_TEST(test_reinject_and_conflict) {
    static uint8_t alt[3][RUPX_MAX_BLOCK_SIZE];
    size_t alt_len[3], i, lt, lc;
    uint8_t cb1[32], cb2[32], t[256], conflict[256], tid[32];
    const uint8_t *txs[1];
    size_t lens[1];
    rupx_node_entry *e;
    for (i = 0; i < 183; i++) RUPX_CHECK_EQ_INT(mine(&a, NULL, NULL, 0, 0, NULL, NULL), RUPX_OK);
    share(0);
    RUPX_CHECK_EQ_INT(b.tip_height, 183);
    coinbase_txid(&a, 1, cb1);
    coinbase_txid(&a, 2, cb2);

    /* Round 1: T confirmed on a; b's longer chain (2 blocks) does not include it. */
    lt = spend(cb1, 5000, t);
    RUPX_CHECK_EQ_INT(rupx_mempool_accept(&mpa, t, lt, tid), RUPX_OK);
    txs[0] = t; lens[0] = lt;
    RUPX_CHECK_EQ_INT(mine(&a, txs, lens, 1, 5000, NULL, NULL), RUPX_OK);
    RUPX_CHECK_EQ_INT(mpa.count, 0);
    for (i = 0; i < 2; i++) RUPX_CHECK_EQ_INT(mine(&b, NULL, NULL, 0, 0, alt[i], &alt_len[i]), RUPX_OK);
    for (i = 0; i < 2; i++) RUPX_CHECK_EQ_INT(rupx_cs_accept_block(&a, alt[i], alt_len[i], &e), RUPX_OK);
    RUPX_CHECK_EQ_INT(a.tip_height, 185);
    RUPX_CHECK(rupx_mempool_find(&mpa, tid) != NULL); /* back in the pool, ready for the next block */

    /* Round 2: a confirms T and T2 (T2 spends block 2's coinbase). b, still at a's previous tip,
     * builds a longer chain whose first block spends that same coin differently. After the reorg,
     * T is back in the pool and T2 is not: the new chain already spent its coin. */
    {
        uint8_t t2[256], t2id[32];
        const uint8_t *two[2];
        size_t two_len[2], l2 = spend(cb2, 6000, t2);
        RUPX_CHECK_EQ_INT(rupx_mempool_accept(&mpa, t2, l2, t2id), RUPX_OK);
        RUPX_CHECK_EQ_INT(b.tip_height, a.tip_height); /* both at 185 */
        two[0] = t; two_len[0] = lt;
        two[1] = t2; two_len[1] = l2;
        RUPX_CHECK_EQ_INT(mine(&a, two, two_len, 2, 5000 + 6000, NULL, NULL), RUPX_OK);
        RUPX_CHECK_EQ_INT(mpa.count, 0);
        lc = spend(cb2, 7000, conflict);
        txs[0] = conflict; lens[0] = lc;
        RUPX_CHECK_EQ_INT(mine(&b, txs, lens, 1, 7000, alt[0], &alt_len[0]), RUPX_OK);
        RUPX_CHECK_EQ_INT(mine(&b, NULL, NULL, 0, 0, alt[1], &alt_len[1]), RUPX_OK);
        for (i = 0; i < 2; i++) RUPX_CHECK_EQ_INT(rupx_cs_accept_block(&a, alt[i], alt_len[i], &e), RUPX_OK);
        RUPX_CHECK_EQ_INT(a.tip_height, 187);
        RUPX_CHECK(rupx_mempool_find(&mpa, tid) != NULL);  /* T: still valid, reinjected */
        RUPX_CHECK(rupx_mempool_find(&mpa, t2id) == NULL); /* T2: conflicts with the new chain */
        RUPX_CHECK_EQ_INT(mpa.count, 1);
    }
}

int main(void) {
    const char *tmp = getenv("TMPDIR") ? getenv("TMPDIR") : ".";
    uint8_t msg[32] = {0}, sig[64];
    char cmd[700];
    snprintf(dir_a, sizeof dir_a, "%s/rupx_rm_a_%d", tmp, (int)getpid());
    snprintf(dir_b, sizeof dir_b, "%s/rupx_rm_b_%d", tmp, (int)getpid());
    memset(sk, 0x0b, 32);
    rupx_schnorr_sign(sig, pk, msg, sk, NULL);
    if (rupx_cs_open(&a, RUPX_NET_REGTEST, dir_a) || rupx_cs_open(&b, RUPX_NET_REGTEST, dir_b)) return 1;
    rupx_mempool_init(&mpa, &a);
    a.on_connect = on_conn;
    a.on_disconnect = on_disc;
    a.hook_ctx = &mpa;
    RUPX_RUN(test_reinject_and_conflict);
    rupx_mempool_free(&mpa);
    rupx_cs_close(&a);
    rupx_cs_close(&b);
    snprintf(cmd, sizeof cmd, "rm -rf '%s' '%s'", dir_a, dir_b);
    if (system(cmd) != 0) fprintf(stderr, "cleanup failed\n");
    return RUPX_TEST_RESULT();
}
