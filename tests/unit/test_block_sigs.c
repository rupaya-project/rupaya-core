/* Parallel signature checks in block validation: the same block gives the same verdict, and the
 * same error, on 1 and on 4 threads; a single bad signature among 1,500 is caught. */
#define _POSIX_C_SOURCE 200809L
#include "miner.h"
#include "rupx/error.h"
#include "rupx/schnorr.h"
#include "rupx_test.h"

#include <stdlib.h>
#include <time.h>
#include <unistd.h>

#define FAN 1500

static char dirs[3][256];
static uint8_t blk[RUPX_MAX_BLOCK_SIZE], sk[32], pk[32];
static rupx_chainstate cs[3]; /* [0] builds blocks; [1] checks on 1 thread, [2] on 4 */

static double seconds(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (double)ts.tv_sec + ts.tv_nsec / 1e9;
}

/* Build a block on cs[0]'s tip with these transactions (not validated here) and grind it. */
static size_t build(const uint8_t *const *txs, const size_t *lens, size_t n, uint64_t fees) {
    rupx_node_entry *tip = rupx_cs_tip(&cs[0]);
    uint8_t key[32];
    size_t len;
    if (rupx_template_build(&cs[0], pk, txs, lens, n, fees, blk, sizeof blk, &len)) abort();
    rupx_cs_seed_key(tip, tip->ce.height + 1, key);
    if (rupx_template_grind(key, blk, 1000)) abort();
    return len;
}

static void accept_all(size_t len) {
    rupx_node_entry *e;
    int i;
    for (i = 0; i < 3; i++)
        if (rupx_cs_accept_block(&cs[i], blk, len, &e) != RUPX_OK) abort();
}

/* A transaction spending n_in outputs of pk (all of `amount`), paying n_out equal outputs to pk,
 * every input signed. Returns its length. */
static size_t make_tx(const uint8_t (*prev)[32], const uint32_t *idx, size_t n_in, uint64_t amount, size_t n_out,
                      uint64_t out_each, uint8_t *buf, size_t cap) {
    static rupx_txin tin[FAN + 1];
    static rupx_txout tout[FAN + 1], spent[FAN + 1];
    rupx_writer w;
    rupx_tx tx;
    size_t i;
    uint8_t zero[64] = {0};
    rupx_writer_init(&w, buf, cap);
    rupx_write_varint(&w, 1);
    rupx_write_varint(&w, n_in);
    for (i = 0; i < n_in; i++) {
        rupx_write_raw(&w, prev[i], 32);
        rupx_write_varint(&w, idx[i]);
        rupx_write_varint(&w, 0);
    }
    rupx_write_varint(&w, n_out);
    for (i = 0; i < n_out; i++) {
        rupx_write_varint(&w, out_each);
        rupx_write_u8(&w, RUPX_PAY_KEY);
        rupx_write_raw(&w, pk, 32);
    }
    rupx_write_varint(&w, 0);
    for (i = 0; i < n_in; i++) {
        rupx_write_varint(&w, 1);
        rupx_write_bytes(&w, zero, 64);
    }
    if (w.err || rupx_tx_parse(&tx, buf, w.len, tin, FAN + 1, tout, FAN + 1)) abort();
    for (i = 0; i < n_in; i++) {
        spent[i].amount = amount;
        spent[i].type = RUPX_PAY_KEY;
        spent[i].payload = pk;
        spent[i].payload_len = 32;
    }
    for (i = 0; i < n_in; i++) {
        uint8_t sh[32], sig[64], pkx[32];
        rupx_sighash(&tx, spent, i, sh);
        rupx_schnorr_sign(sig, pkx, sh, sk, NULL);
        memcpy(buf + tx.base_len + i * 66 + 2, sig, 64);
    }
    return w.len;
}

RUPX_TEST(test_parallel_block_signatures) {
    static uint8_t fan[FAN * 45 + 200], all[FAN * 110 + 200], prev[FAN][32];
    static uint32_t idx[FAN];
    const uint64_t reward = 19025875190ULL, each = reward / FAN, total = each * FAN;
    const uint8_t *txs[1];
    size_t lens[1], len, i, fan_len, all_len;
    uint8_t cb[32];
    rupx_node_entry *e;
    rupx_block b;
    static rupx_tx t[2];
    static rupx_txin in[2];
    static rupx_txout out[4];
    static uint8_t raw[RUPX_MAX_BLOCK_SIZE];
    double t0, t1, t2;
    int err1, err4;

    /* Block 1's coinbase, matured, fans out into FAN coins. */
    rupx_cs_read_block(&cs[0], rupx_cs_at(&cs[0], 1), raw, sizeof raw, &len);
    rupx_block_parse(&b, raw, len, t, 2, in, 2, out, 4);
    rupx_txid(&b.txs[0], cb);
    idx[0] = 0;
    memcpy(prev[0], cb, 32);
    fan_len = make_tx((const uint8_t(*)[32])prev, idx, 1, reward, FAN, each, fan, sizeof fan);
    txs[0] = fan;
    lens[0] = fan_len;
    accept_all(build(txs, lens, 1, reward - total));

    /* One transaction spending all FAN coins: FAN signature checks in one block. */
    {
        static rupx_txin fin[2];
        static rupx_txout fout[FAN];
        rupx_tx ft;
        uint8_t fid[32];
        rupx_tx_parse(&ft, fan, fan_len, fin, 2, fout, FAN);
        rupx_txid(&ft, fid);
        for (i = 0; i < FAN; i++) {
            memcpy(prev[i], fid, 32);
            idx[i] = (uint32_t)i;
        }
    }
    all_len = make_tx((const uint8_t(*)[32])prev, idx, FAN, each, 1, total - 100000, all, sizeof all);

    /* A single forged signature, deep inside: both thread counts refuse it, with the same error. */
    all[all_len - 66 * 800 + 10] ^= 1;
    txs[0] = all;
    lens[0] = all_len;
    len = build(txs, lens, 1, 100000);
    err1 = rupx_cs_accept_block(&cs[1], blk, len, &e);
    err4 = rupx_cs_accept_block(&cs[2], blk, len, &e);
    RUPX_CHECK_EQ_INT(err1, RUPX_ERR_INVALID_SIG);
    RUPX_CHECK_EQ_INT(err4, RUPX_ERR_INVALID_SIG);
    RUPX_CHECK_EQ_INT((long)cs[1].tip_height, (long)cs[0].tip_height);
    RUPX_CHECK_EQ_INT((long)cs[2].tip_height, (long)cs[0].tip_height);
    all[all_len - 66 * 800 + 10] ^= 1;

    /* The honest block: accepted on both, the same tip. */
    len = build(txs, lens, 1, 100000);
    t0 = seconds();
    RUPX_CHECK_EQ_INT(rupx_cs_accept_block(&cs[1], blk, len, &e), RUPX_OK);
    t1 = seconds();
    RUPX_CHECK_EQ_INT(rupx_cs_accept_block(&cs[2], blk, len, &e), RUPX_OK);
    t2 = seconds();
    RUPX_CHECK(memcmp(rupx_cs_tip(&cs[1])->ce.hash, rupx_cs_tip(&cs[2])->ce.hash, 32) == 0);
    RUPX_CHECK_EQ_INT((long)cs[1].tip_height, (long)cs[0].tip_height + 1);
    printf("  block with %d signatures: %.3f s on 1 thread, %.3f s on 4\n", FAN, t1 - t0, t2 - t1);
}

int main(void) {
    const char *tmp = getenv("TMPDIR") ? getenv("TMPDIR") : ".";
    uint8_t msg[32] = {0}, sig[64];
    char cmd[900];
    int i, k;
    for (i = 0; i < 3; i++) {
        snprintf(dirs[i], sizeof dirs[i], "%s/rupx_bs%d_%d", tmp, i, (int)getpid());
        if (rupx_cs_open(&cs[i], RUPX_NET_REGTEST, dirs[i])) return 1;
    }
    cs[0].verify_threads = cs[1].verify_threads = 1;
    cs[2].verify_threads = 4;
    memset(sk, 0x0d, 32);
    rupx_schnorr_sign(sig, pk, msg, sk, NULL);
    for (k = 0; k < 181; k++) accept_all(build(NULL, NULL, 0, 0)); /* block 1's coinbase matures */
    RUPX_RUN(test_parallel_block_signatures);
    for (i = 0; i < 3; i++) rupx_cs_close(&cs[i]);
    snprintf(cmd, sizeof cmd, "rm -rf '%s' '%s' '%s'", dirs[0], dirs[1], dirs[2]);
    if (system(cmd) != 0) fprintf(stderr, "cleanup failed\n");
    return RUPX_TEST_RESULT();
}
