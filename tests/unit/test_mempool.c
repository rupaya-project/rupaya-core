/* T053: mempool relay policy over a regtest chain with mature coinbases. */
#define _POSIX_C_SOURCE 200809L
#include "mempool.h"
#include "miner.h"
#include "rupx/error.h"
#include "rupx/schnorr.h"
#include "rupx/silentpay.h"
#include "rupx_test.h"

#include <stdlib.h>
#include <unistd.h>

static char dir[256];
static uint8_t blk[RUPX_MAX_BLOCK_SIZE], sk[32], pk[32];
static rupx_chainstate cs;
static rupx_mempool mp;

static void on_connect(void *ctx, const rupx_block *b) {
    rupx_mempool_block_connected(ctx, b);
}

static int mine(const uint8_t *const *txs, const size_t *lens, size_t n, uint64_t fees) {
    rupx_node_entry *tip = rupx_cs_tip(&cs), *e;
    uint8_t key[32];
    size_t len;
    int err;
    if ((err = rupx_template_build(&cs, pk, txs, lens, n, fees, blk, sizeof blk, &len))) return err;
    rupx_cs_seed_key(tip, tip->ce.height + 1, key);
    if ((err = rupx_template_grind(key, blk, 1000))) return err;
    return rupx_cs_accept_block(&cs, blk, len, &e);
}

/* A 1-in/1-out PAY_KEY spend of (prev, index) worth `in_amount`, signed with sk, paying back to pk. */
static size_t spend(const uint8_t prev[32], uint32_t index, uint64_t in_amount, uint64_t fee, uint8_t *out) {
    rupx_writer w;
    rupx_tx tx;
    rupx_txin tin;
    rupx_txout tout, coin;
    uint8_t sig[64] = {0}, sh[32], pkx[32];
    size_t sig_pos;
    rupx_writer_init(&w, out, 256);
    rupx_write_varint(&w, 1);
    rupx_write_varint(&w, 1);
    rupx_write_raw(&w, prev, 32);
    rupx_write_varint(&w, index);
    rupx_write_varint(&w, 0);
    rupx_write_varint(&w, 1);
    rupx_write_varint(&w, in_amount - fee);
    rupx_write_u8(&w, RUPX_PAY_KEY);
    rupx_write_raw(&w, pk, 32);
    rupx_write_varint(&w, 0);
    rupx_write_varint(&w, 1);
    sig_pos = w.len + 1;
    rupx_write_bytes(&w, sig, 64);
    rupx_tx_parse(&tx, out, w.len, &tin, 1, &tout, 1);
    coin.amount = in_amount;
    coin.type = RUPX_PAY_KEY;
    coin.payload = pk;
    coin.payload_len = 32;
    rupx_sighash(&tx, &coin, 0, sh);
    rupx_schnorr_sign(sig, pkx, sh, sk, NULL);
    memcpy(out + sig_pos, sig, 64);
    return w.len;
}

static void coinbase_txid(uint32_t height, uint8_t txid[32]) {
    static uint8_t b[RUPX_MAX_BLOCK_SIZE];
    static rupx_tx txs[2];
    static rupx_txin ins[4];
    static rupx_txout outs[4];
    rupx_block blkp;
    size_t len;
    rupx_cs_read_block(&cs, rupx_cs_at(&cs, height), b, sizeof b, &len);
    rupx_block_parse(&blkp, b, len, txs, 2, ins, 4, outs, 4);
    rupx_txid(&blkp.txs[0], txid);
}

RUPX_TEST(test_policy) {
    uint8_t cb1[32], cb2[32], cb3[32], parent[256], child[256], dup[256], cheap[256], rich[256], id[32], pid[32];
    size_t lp, lc, ld, lch, lr;
    const uint64_t reward = 19025875190ULL;
    size_t i;

    for (i = 0; i < 183; i++) RUPX_CHECK_EQ_INT(mine(NULL, NULL, 0, 0), RUPX_OK);
    coinbase_txid(1, cb1);
    coinbase_txid(2, cb2);
    coinbase_txid(3, cb3);

    lp = spend(cb1, 0, reward, 5000, parent);
    RUPX_CHECK_EQ_INT(rupx_mempool_accept(&mp, parent, lp, pid), RUPX_OK);
    RUPX_CHECK_EQ_INT(rupx_mempool_accept(&mp, parent, lp, id), RUPX_ERR_ALREADY_KNOWN);
    /* Child of an unconfirmed parent. */
    lc = spend(pid, 0, reward - 5000, 5000, child);
    RUPX_CHECK_EQ_INT(rupx_mempool_accept(&mp, child, lc, id), RUPX_OK);
    /* Same coin as parent, different fee: a conflict, not a replacement. */
    ld = spend(cb1, 0, reward, 9000, dup);
    RUPX_CHECK_EQ_INT(rupx_mempool_accept(&mp, dup, ld, id), RUPX_ERR_MEMPOOL_CONFLICT);
    /* Below 10 paisa/byte (about 120 bytes needs >= 1,200). */
    lch = spend(cb2, 0, reward, 100, cheap);
    RUPX_CHECK_EQ_INT(rupx_mempool_accept(&mp, cheap, lch, id), RUPX_ERR_FEE_TOO_LOW);
    /* Immature coinbase (block 183 matures at 363). */
    {
        uint8_t cbx[32], imm[256];
        size_t li;
        coinbase_txid(183, cbx);
        li = spend(cbx, 0, reward, 5000, imm);
        RUPX_CHECK_EQ_INT(rupx_mempool_accept(&mp, imm, li, id), RUPX_ERR_IMMATURE);
    }
    RUPX_CHECK_EQ_INT(mp.count, 2);

    /* Eviction: cap at the current size; a richer transaction pushes out the cheapest chain. */
    mp.max_bytes = mp.bytes;
    lr = spend(cb3, 0, reward, 50000, rich);
    RUPX_CHECK_EQ_INT(rupx_mempool_accept(&mp, rich, lr, id), RUPX_OK);
    RUPX_CHECK(rupx_mempool_find(&mp, id) != NULL);
    RUPX_CHECK(rupx_mempool_find(&mp, pid) == NULL); /* parent evicted ... */
    RUPX_CHECK_EQ_INT(mp.count, 1);                  /* ... and its child with it */
    mp.max_bytes = RUPX_MEMPOOL_MAX_BYTES;

    /* A block including the pooled transaction removes it from the pool. */
    {
        const uint8_t *txs[1];
        size_t lens[1];
        txs[0] = rich;
        lens[0] = lr;
        RUPX_CHECK_EQ_INT(mine(txs, lens, 1, 50000), RUPX_OK);
        RUPX_CHECK_EQ_INT(mp.count, 0);
    }
    /* T067: the block's tweak index holds the rich tx's tweak, recomputed independently here. */
    {
        uint8_t *recs, op[1][36], key[1][32], ih[32], want[33], rich_id[32];
        size_t rlen;
        rupx_tx tx;
        rupx_txin tin;
        rupx_txout tout;
        rupx_tx_parse(&tx, rich, lr, &tin, 1, &tout, 1);
        rupx_txid(&tx, rich_id);
        memcpy(op[0], cb3, 32);
        memset(op[0] + 32, 0, 4);
        memcpy(key[0], pk, 32);
        RUPX_CHECK_EQ_INT(rupx_sp_tweak((const uint8_t(*)[36])op, 1, (const uint8_t(*)[32])key, 1, ih, want), RUPX_OK);
        RUPX_CHECK_EQ_INT(rupx_cs_get_tweaks(&cs, rupx_cs_tip(&cs), &recs, &rlen), RUPX_OK);
        RUPX_CHECK_EQ_INT(rlen, 65);
        RUPX_CHECK(rlen == 65 && memcmp(recs, rich_id, 32) == 0 && memcmp(recs + 32, want, 33) == 0);
        free(recs);
    }
    /* A transaction conflicting with the chain is removed when the chain spends its coin. */
    lp = spend(cb1, 0, reward, 5000, parent);
    RUPX_CHECK_EQ_INT(rupx_mempool_accept(&mp, parent, lp, pid), RUPX_OK);
    {
        const uint8_t *txs[1];
        size_t lens[1];
        txs[0] = dup;
        lens[0] = ld;
        RUPX_CHECK_EQ_INT(mine(txs, lens, 1, 9000), RUPX_OK);
        RUPX_CHECK_EQ_INT(mp.count, 0);
    }
}

int main(void) {
    uint8_t msg[32] = {0}, sig[64];
    char cmd[300];
    snprintf(dir, sizeof dir, "%s/rupx_mempool_%d", getenv("TMPDIR") ? getenv("TMPDIR") : ".", (int)getpid());
    memset(sk, 0x05, 32);
    rupx_schnorr_sign(sig, pk, msg, sk, NULL);
    if (rupx_cs_open(&cs, RUPX_NET_REGTEST, dir) != RUPX_OK) return 1;
    rupx_mempool_init(&mp, &cs);
    cs.on_connect = on_connect;
    cs.hook_ctx = &mp;
    RUPX_RUN(test_policy);
    rupx_mempool_free(&mp);
    rupx_cs_close(&cs);
    snprintf(cmd, sizeof cmd, "rm -rf '%s'", dir);
    if (system(cmd) != 0) fprintf(stderr, "cleanup failed\n");
    return RUPX_TEST_RESULT();
}
