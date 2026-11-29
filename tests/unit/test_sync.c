/* T054/T055: two nodes over loopback TCP — handshake, headers-first sync, new-block relay,
 * transaction relay, and banning a peer that sends an invalid block. */
#define _POSIX_C_SOURCE 200809L
#include "miner.h"
#include "node.h"
#include "rupx/envelope.h"
#include "rupx/error.h"
#include "rupx/schnorr.h"
#include "rupx/tcp.h"
#include "rupx_test.h"

#include <stdlib.h>
#include <time.h>
#include <unistd.h>

static rupx_node a, b;
static char dir_a[256], dir_b[256], addr_a[64];
static uint8_t blk[RUPX_MAX_BLOCK_SIZE], sk[32], pk[32];

static int mine_on(rupx_node *n) {
    rupx_node_entry *tip = rupx_cs_tip(&n->cs), *e, *old = tip;
    uint8_t key[32];
    size_t len;
    int err;
    if ((err = rupx_template_build(&n->cs, pk, NULL, NULL, 0, 0, blk, sizeof blk, &len))) return err;
    rupx_cs_seed_key(tip, tip->ce.height + 1, key);
    if ((err = rupx_template_grind(key, blk, 1000))) return err;
    if ((err = rupx_cs_accept_block(&n->cs, blk, len, &e))) return err;
    if (rupx_cs_tip(&n->cs) != old) rupx_node_relay_inv(n, NULL, 2, e->ce.hash);
    return RUPX_OK;
}

/* Step both nodes until cond() holds or ~20 s pass. */
static int run_until(int (*cond)(void)) {
    int i;
    for (i = 0; i < 20000; i++) {
        struct timespec ts = {0, 1000000};
        if (cond()) return 1;
        if (rupx_node_step(&a) + rupx_node_step(&b) == 0) nanosleep(&ts, NULL);
    }
    return cond();
}

static int synced(void) {
    return b.cs.tip_height == a.cs.tip_height &&
           memcmp(rupx_cs_tip(&b.cs)->ce.hash, rupx_cs_tip(&a.cs)->ce.hash, 32) == 0;
}

static int a_has_tx(void) {
    return a.mp.count == 1;
}

RUPX_TEST(test_initial_sync) {
    int i;
    for (i = 0; i < 182; i++) RUPX_CHECK_EQ_INT(mine_on(&a), RUPX_OK);
    RUPX_CHECK_EQ_INT(rupx_node_connect(&b, addr_a), RUPX_OK);
    RUPX_CHECK(run_until(synced));
    printf("b synced to height %u\n", b.cs.tip_height);
}

RUPX_TEST(test_new_block_relay) {
    RUPX_CHECK_EQ_INT(mine_on(&a), RUPX_OK);
    RUPX_CHECK(run_until(synced));
    RUPX_CHECK_EQ_INT(b.cs.tip_height, 183);
}

RUPX_TEST(test_tx_relay) {
    /* Spend block 1's coinbase on b; it must reach a's mempool. */
    static uint8_t buf[RUPX_MAX_BLOCK_SIZE];
    static rupx_tx txs[2];
    static rupx_txin ins[4];
    static rupx_txout outs[4];
    rupx_block bp;
    uint8_t cbid[32], raw[256], sig[64] = {0}, sh[32], pkx[32], txid[32];
    rupx_writer w;
    rupx_tx tx;
    rupx_txin tin;
    rupx_txout tout, coin;
    size_t len, sig_pos;
    rupx_cs_read_block(&b.cs, rupx_cs_at(&b.cs, 1), buf, sizeof buf, &len);
    rupx_block_parse(&bp, buf, len, txs, 2, ins, 4, outs, 4);
    rupx_txid(&bp.txs[0], cbid);
    rupx_writer_init(&w, raw, sizeof raw);
    rupx_write_varint(&w, 1); rupx_write_varint(&w, 1); rupx_write_raw(&w, cbid, 32);
    rupx_write_varint(&w, 0); rupx_write_varint(&w, 0); rupx_write_varint(&w, 1);
    rupx_write_varint(&w, bp.txs[0].out[0].amount - 5000); rupx_write_u8(&w, RUPX_PAY_KEY);
    rupx_write_raw(&w, pk, 32); rupx_write_varint(&w, 0); rupx_write_varint(&w, 1);
    sig_pos = w.len + 1;
    rupx_write_bytes(&w, sig, 64);
    rupx_tx_parse(&tx, raw, w.len, &tin, 1, &tout, 1);
    coin = bp.txs[0].out[0];
    rupx_sighash(&tx, &coin, 0, sh);
    rupx_schnorr_sign(sig, pkx, sh, sk, NULL);
    memcpy(raw + sig_pos, sig, 64);
    RUPX_CHECK_EQ_INT(rupx_mempool_accept(&b.mp, raw, w.len, txid), RUPX_OK);
    rupx_node_relay_inv(&b, NULL, 1, txid);
    RUPX_CHECK(run_until(a_has_tx));
}

RUPX_TEST(test_invalid_block_bans_peer) {
    rupx_transport c = {&rupx_tcp_ops, NULL, 0};
    uint8_t env[512], payload[128];
    rupx_writer w, pw;
    rupx_peer *p = NULL;
    size_t i;
    int k;
    RUPX_CHECK_EQ_INT(c.ops->open(&c, "net=regtest"), 0);
    /* VERSION (any nonce but a's), then a block whose header claims a wrong Merkle root. */
    rupx_writer_init(&pw, payload, sizeof payload);
    rupx_write_u32(&pw, 1); rupx_write_u64(&pw, 0); rupx_write_u64(&pw, 0); rupx_write_varint(&pw, 0);
    rupx_write_bytes(&pw, (const uint8_t *)"evil", 4); rupx_write_u64(&pw, 12345);
    rupx_writer_init(&w, env, sizeof env);
    rupx_envelope_encode(&w, RUPX_NET_REGTEST, RUPX_MSG_VERSION, payload, pw.len);
    RUPX_CHECK_EQ_INT(c.ops->send(&c, addr_a, env, w.len), 0);
    {
        static uint8_t bad[RUPX_MAX_BLOCK_SIZE + 64];
        size_t len;
        rupx_template_build(&a.cs, pk, NULL, NULL, 0, 0, bad, RUPX_MAX_BLOCK_SIZE, &len);
        bad[40] ^= 1; /* corrupt merkle_root */
        rupx_writer_init(&w, blk, sizeof blk);
        rupx_envelope_encode(&w, RUPX_NET_REGTEST, RUPX_MSG_BLOCK, bad, len);
        RUPX_CHECK_EQ_INT(c.ops->send(&c, addr_a, blk, w.len), 0);
    }
    for (k = 0; k < 5000 && !p; k++) {
        struct timespec ts = {0, 1000000};
        rupx_node_step(&a);
        for (i = 0; i < a.n_peers; i++)
            if (a.peers[i].banned_until > a.now()) p = &a.peers[i];
        nanosleep(&ts, NULL);
    }
    RUPX_CHECK(p != NULL);
    RUPX_CHECK(p && p->score >= RUPX_BAN_SCORE);
    c.ops->close(&c);
}

int main(void) {
    const char *tmp = getenv("TMPDIR") ? getenv("TMPDIR") : ".";
    uint8_t msg[32] = {0}, sig[64];
    char cmd[700];
    snprintf(dir_a, sizeof dir_a, "%s/rupx_sync_a_%d", tmp, (int)getpid());
    snprintf(dir_b, sizeof dir_b, "%s/rupx_sync_b_%d", tmp, (int)getpid());
    memset(sk, 0x09, 32);
    rupx_schnorr_sign(sig, pk, msg, sk, NULL);
    if (rupx_node_open(&a, RUPX_NET_REGTEST, dir_a, "127.0.0.1:0", NULL) ||
        rupx_node_open(&b, RUPX_NET_REGTEST, dir_b, NULL, NULL))
        return 1;
    snprintf(addr_a, sizeof addr_a, "127.0.0.1:%u", rupx_tcp_listen_port(&a.tcp));
    RUPX_RUN(test_initial_sync);
    RUPX_RUN(test_new_block_relay);
    RUPX_RUN(test_tx_relay);
    RUPX_RUN(test_invalid_block_bans_peer);
    rupx_node_close(&a);
    rupx_node_close(&b);
    snprintf(cmd, sizeof cmd, "rm -rf '%s' '%s'", dir_a, dir_b);
    if (system(cmd) != 0) fprintf(stderr, "cleanup failed\n");
    return RUPX_TEST_RESULT();
}
