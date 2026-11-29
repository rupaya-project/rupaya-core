/* T052: crash safety. (1) SIGKILL a miner mid-flight, reopen, state is consistent. (2) Delete the
 * chain state; it rebuilds from the block store to the same tip and UTXO set. (3) A block stored
 * but never indexed (crash between the two writes) is recovered on open. */
#define _POSIX_C_SOURCE 200809L
#include "chainstate.h"
#include "miner.h"
#include "rupx/error.h"
#include "rupx_test.h"

#include <signal.h>
#include <sys/stat.h>
#include <stdlib.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

static char dir[256];
static uint8_t blk[RUPX_MAX_BLOCK_SIZE];
static const uint8_t payout[32] = {7};

static int mine_one(rupx_chainstate *cs, size_t *len_out, int accept) {
    rupx_node_entry *tip = rupx_cs_tip(cs), *e;
    uint8_t key[32];
    size_t len;
    int err;
    if ((err = rupx_template_build(cs, payout, NULL, NULL, 0, 0, blk, sizeof blk, &len))) return err;
    rupx_cs_seed_key(tip, tip->ce.height + 1, key);
    if ((err = rupx_template_grind(key, blk, 1000))) return err;
    if (len_out) *len_out = len;
    return accept ? rupx_cs_accept_block(cs, blk, len, &e) : RUPX_OK;
}

/* Invariant with no spends: one UTXO per connected non-genesis block. */
static void check_consistent(rupx_chainstate *cs) {
    RUPX_CHECK_EQ_INT(rupx_cs_coin_count(cs), cs->tip_height);
}

RUPX_TEST(test_sigkill_mid_mining) {
    rupx_chainstate cs;
    int round;
    uint32_t prev_tip = 0;
    for (round = 0; round < 3; round++) {
        pid_t pid = fork();
        if (pid == 0) {
            rupx_chainstate c;
            if (rupx_cs_open(&c, RUPX_NET_REGTEST, dir) != RUPX_OK) _exit(2);
            for (;;) mine_one(&c, NULL, 1);
        }
        {
            /* Wait until the child has written at least 5 more blocks, then kill it at a random
             * moment within the next 100 ms so the kill lands during ordinary block writing. */
            char path[300];
            struct stat st;
            off_t start = -1;
            int i;
            struct timespec tick = {0, 5000000L}, jitter;
            snprintf(path, sizeof path, "%s/blocks.dat", dir);
            for (i = 0; i < 12000; i++) { /* up to 60 s (sanitizer builds start RandomX slowly) */
                if (stat(path, &st) == 0) {
                    if (start < 0) start = st.st_size;
                    else if (st.st_size > start + 5 * 250) break;
                }
                nanosleep(&tick, NULL);
            }
            jitter.tv_sec = 0;
            jitter.tv_nsec = (long)(rand() % 100) * 1000000L;
            nanosleep(&jitter, NULL);
        }
        kill(pid, SIGKILL);
        waitpid(pid, NULL, 0);
        RUPX_CHECK_EQ_INT(rupx_cs_open(&cs, RUPX_NET_REGTEST, dir), RUPX_OK);
        printf("round %d: tip %u after SIGKILL, torn tail %llu bytes, recovered %llu blocks\n", round,
               cs.tip_height, (unsigned long long)cs.bs.truncated_bytes, (unsigned long long)cs.recovered_blocks);
        check_consistent(&cs);
        RUPX_CHECK(cs.tip_height > prev_tip); /* the child really was mining before the kill */
        prev_tip = cs.tip_height;
        rupx_cs_close(&cs);
    }
}

RUPX_TEST(test_rebuild_from_blocks) {
    rupx_chainstate cs;
    uint8_t tip[32];
    uint32_t height;
    char cmd[400];
    RUPX_CHECK_EQ_INT(rupx_cs_open(&cs, RUPX_NET_REGTEST, dir), RUPX_OK);
    while (cs.tip_height < 20) mine_one(&cs, NULL, 1);
    height = cs.tip_height;
    memcpy(tip, rupx_cs_tip(&cs)->ce.hash, 32);
    rupx_cs_close(&cs);
    snprintf(cmd, sizeof cmd, "rm -rf '%s/chainstate'", dir);
    RUPX_CHECK_EQ_INT(system(cmd), 0);
    RUPX_CHECK_EQ_INT(rupx_cs_open(&cs, RUPX_NET_REGTEST, dir), RUPX_OK);
    RUPX_CHECK_EQ_INT(cs.tip_height, height);
    RUPX_CHECK(memcmp(rupx_cs_tip(&cs)->ce.hash, tip, 32) == 0);
    RUPX_CHECK(cs.recovered_blocks >= height); /* every block re-validated */
    check_consistent(&cs);
    rupx_cs_close(&cs);
}

RUPX_TEST(test_stored_but_not_indexed) {
    rupx_chainstate cs;
    uint64_t off;
    size_t len;
    uint32_t height;
    RUPX_CHECK_EQ_INT(rupx_cs_open(&cs, RUPX_NET_REGTEST, dir), RUPX_OK);
    height = cs.tip_height;
    RUPX_CHECK_EQ_INT(mine_one(&cs, &len, 0), RUPX_OK);
    RUPX_CHECK_EQ_INT(rupx_blockstore_append(&cs.bs, blk, len, &off), RUPX_OK); /* "crash" here */
    rupx_cs_close(&cs);
    RUPX_CHECK_EQ_INT(rupx_cs_open(&cs, RUPX_NET_REGTEST, dir), RUPX_OK);
    RUPX_CHECK_EQ_INT(cs.recovered_blocks, 1);
    RUPX_CHECK_EQ_INT(cs.tip_height, height + 1);
    check_consistent(&cs);
    rupx_cs_close(&cs);
}

int main(void) {
    char cmd[300];
    srand((unsigned)time(NULL));
    snprintf(dir, sizeof dir, "%s/rupx_recovery_%d", getenv("TMPDIR") ? getenv("TMPDIR") : ".", (int)getpid());
    RUPX_RUN(test_sigkill_mid_mining);
    RUPX_RUN(test_rebuild_from_blocks);
    RUPX_RUN(test_stored_but_not_indexed);
    snprintf(cmd, sizeof cmd, "rm -rf '%s'", dir);
    if (system(cmd) != 0) fprintf(stderr, "cleanup failed\n");
    return RUPX_TEST_RESULT();
}
