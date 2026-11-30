/* US7 acceptance 1 (T123, T124): a Monero miner's work, committed to a RUPX template, produces a
 * valid RUPX block through createauxblock/submitauxblock; wrong commitments are refused; a seed
 * is refused once its uses span more than 2,112 blocks (SPEC.md §5.5 step 6). */
#define _POSIX_C_SOURCE 200809L
#include "auxrpc.h"
#include "miner.h"
#include "rupx/auxpow.h"
#include "rupx/error.h"
#include "rupx/schnorr.h"
#include "rupx_test.h"

#include <stdlib.h>
#include <unistd.h>

static char dir[256];
static rupx_node node;
static uint8_t pk[32], blk[RUPX_MAX_BLOCK_SIZE];

/* A Monero block (header, v2 coinbase, 3 tx hashes) whose coinbase commits to `commit`. */
static size_t monero_block(const uint8_t commit[32], uint32_t nonce, uint8_t *out) {
    rupx_writer w;
    uint8_t key[32], extra[80];
    size_t el = 0, i;
    rupx_writer_init(&w, out, 1024);
    rupx_write_varint(&w, 16);
    rupx_write_varint(&w, 16);
    rupx_write_varint(&w, 1700000000);
    for (i = 0; i < 32; i++) rupx_write_u8(&w, (uint8_t)i);   /* prev_id */
    rupx_write_u32(&w, nonce);
    memset(key, 0x42, 32);
    extra[el++] = 0x01;                                       /* tx public key */
    memcpy(extra + el, key, 32);
    el += 32;
    extra[el++] = 0x03;                                       /* merge-mining tag: 1 chain, nonce 0 */
    extra[el++] = 33;
    extra[el++] = 0x00;
    memcpy(extra + el, commit, 32);
    el += 32;
    rupx_write_varint(&w, 2);                                 /* miner tx */
    rupx_write_varint(&w, 60);
    rupx_write_varint(&w, 1);
    rupx_write_u8(&w, 0xff);
    rupx_write_varint(&w, 3000000);
    rupx_write_varint(&w, 1);
    rupx_write_varint(&w, 600000000000ULL);
    rupx_write_u8(&w, 0x02);
    rupx_write_raw(&w, key, 32);
    rupx_write_bytes(&w, extra, el);
    rupx_write_u8(&w, 0x00);
    rupx_write_varint(&w, 3);                                 /* other transactions */
    for (i = 0; i < 3 * 32; i++) rupx_write_u8(&w, (uint8_t)(0xa0 + i));
    return w.len;
}

/* Submit a merge-mined block with this seed, grinding the Monero nonce until the work meets the
 * (regtest) target. Returns the result of the first submission that was not BAD_POW. */
static int merge_mine(const uint8_t seed[32], const uint8_t *commit_override) {
    uint8_t aux[32], mb[1024];
    uint32_t target, height, nonce;
    int err = RUPX_ERR_BAD_POW;
    if (rupx_aux_create(&node, pk, aux, &target, &height)) return RUPX_ERR_IO;
    for (nonce = 0; nonce < 200 && err == RUPX_ERR_BAD_POW; nonce++) {
        size_t len = monero_block(commit_override ? commit_override : aux, nonce, mb);
        err = rupx_aux_submit(&node, aux, mb, len, NULL, 0, seed);
    }
    return err;
}

static void mine_plain(int k) {
    while (k-- > 0) {
        rupx_node_entry *tip = rupx_cs_tip(&node.cs), *e;
        uint8_t key[32];
        size_t len;
        if (rupx_template_build(&node.cs, pk, NULL, NULL, 0, 0, blk, sizeof blk, &len)) abort();
        rupx_cs_seed_key(tip, tip->ce.height + 1, key);
        if (rupx_template_grind(key, blk, 1000) || rupx_cs_accept_block(&node.cs, blk, len, &e)) abort();
    }
}

RUPX_TEST(test_merge_mined_block) {
    uint8_t seed[32], other[32];
    uint32_t before = node.cs.tip_height;
    rupx_node_entry *tip;
    memset(seed, 0x5e, 32);
    RUPX_CHECK_EQ_INT(merge_mine(seed, NULL), RUPX_OK);
    tip = rupx_cs_tip(&node.cs);
    RUPX_CHECK_EQ_INT((long)node.cs.tip_height, (long)before + 1);
    RUPX_CHECK(tip->auxpow != NULL && tip->header[RUPX_HEADER_LEN - 1] == 1);
    /* Committing to anything else is refused; so is a template the node never issued. */
    memset(other, 0x77, 32);
    RUPX_CHECK_EQ_INT(merge_mine(seed, other), RUPX_ERR_AUXPOW_COMMIT);
    {
        uint8_t mb[1024];
        size_t len = monero_block(other, 0, mb);
        RUPX_CHECK_EQ_INT(rupx_aux_submit(&node, other, mb, len, NULL, 0, seed), RUPX_ERR_MISSING_INPUT);
    }
    RUPX_CHECK_EQ_INT((long)node.cs.tip_height, (long)before + 1);
}

RUPX_TEST(test_survives_restart) {
    uint8_t tip[32];
    rupx_node_entry *e;
    memcpy(tip, rupx_cs_tip(&node.cs)->ce.hash, 32);
    rupx_node_close(&node);
    RUPX_CHECK_EQ_INT(rupx_node_open_bare(&node, RUPX_NET_REGTEST, dir), RUPX_OK);
    e = rupx_cs_tip(&node.cs);
    RUPX_CHECK(memcmp(e->ce.hash, tip, 32) == 0);
    RUPX_CHECK(e->auxpow != NULL); /* the proof was stored with its header */
}

RUPX_TEST(test_seed_cap) {
    uint8_t seed[32], fresh[32];
    memset(seed, 0x5e, 32); /* first used by test_merge_mined_block, at height h0 */
    memset(fresh, 0x6f, 32);
    mine_plain(1990);
    RUPX_CHECK_EQ_INT(merge_mine(seed, NULL), RUPX_OK); /* ~1,991 after the first use: allowed */
    mine_plain(200);
    /* The nearest earlier use is ~200 blocks back, and its first use ~2,192: over the cap. */
    RUPX_CHECK_EQ_INT(merge_mine(seed, NULL), RUPX_ERR_AUXPOW_SEED);
    RUPX_CHECK_EQ_INT(merge_mine(fresh, NULL), RUPX_OK); /* a fresh key is fine */
}

int main(void) {
    const char *tmp = getenv("TMPDIR") ? getenv("TMPDIR") : ".";
    uint8_t sk[32], msg[32] = {0}, sig[64];
    char cmd[400];
    snprintf(dir, sizeof dir, "%s/rupx_mm_%d", tmp, (int)getpid());
    memset(sk, 0x21, 32);
    rupx_schnorr_sign(sig, pk, msg, sk, NULL);
    if (rupx_node_open_bare(&node, RUPX_NET_REGTEST, dir)) return 1;
    RUPX_RUN(test_merge_mined_block);
    RUPX_RUN(test_survives_restart);
    RUPX_RUN(test_seed_cap);
    rupx_node_close(&node);
    snprintf(cmd, sizeof cmd, "rm -rf '%s'", dir);
    if (system(cmd) != 0) fprintf(stderr, "cleanup failed\n");
    return RUPX_TEST_RESULT();
}
