/* T114: rupx_cs_accept_headers checks proof of work on several threads with exactly the results of
 * one-at-a-time acceptance; a bad header stops the batch there; progress survives a restart. */
#define _POSIX_C_SOURCE 200809L
#include "miner.h"
#include "rupx/consensus.h"
#include "rupx/error.h"
#include "rupx/pow.h"
#include "rupx/schnorr.h"
#include "rupx_test.h"

#include <stdlib.h>
#include <time.h>
#include <unistd.h>

#define N 300

static char dirs[5][256];
static uint8_t blk[RUPX_MAX_BLOCK_SIZE], pk[32];
static uint8_t headers[N][RUPX_HEADER_LEN];
static rupx_chainstate a;

static int mine(rupx_chainstate *cs) {
    rupx_node_entry *tip = rupx_cs_tip(cs), *e;
    uint8_t key[32];
    size_t len;
    int err;
    if ((err = rupx_template_build(cs, pk, NULL, NULL, 0, 0, blk, sizeof blk, &len))) return err;
    rupx_cs_seed_key(tip, tip->ce.height + 1, key);
    if ((err = rupx_template_grind(key, blk, 1000))) return err;
    return rupx_cs_accept_block(cs, blk, len, &e);
}

/* A run of standalone-mined headers laid end to end (no §5.5 proofs). */
static int accept_flat(rupx_chainstate *cs, const uint8_t *flat, size_t n, size_t *kept, rupx_node_entry **last) {
    static const uint8_t *h[N], *aux[N];
    static size_t alen[N];
    size_t i;
    for (i = 0; i < n; i++) {
        h[i] = flat + i * RUPX_HEADER_LEN;
        aux[i] = NULL;
        alen[i] = 0;
    }
    return rupx_cs_accept_headers(cs, h, aux, alen, n, kept, last);
}

static double seconds(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (double)ts.tv_sec + ts.tv_nsec / 1e9;
}

static void open_cs(rupx_chainstate *cs, int i, unsigned threads) {
    if (rupx_cs_open(cs, RUPX_NET_REGTEST, dirs[i])) abort();
    cs->verify_threads = threads;
}

RUPX_TEST(test_parallel_matches_serial) {
    rupx_chainstate s, p;
    rupx_node_entry *last;
    size_t kept;
    double t0, t1, t2;
    open_cs(&s, 1, 1);
    open_cs(&p, 2, 4);
    t0 = seconds();
    RUPX_CHECK_EQ_INT(accept_flat(&s, headers[0], N, &kept, &last), RUPX_OK);
    RUPX_CHECK_EQ_INT((long)kept, (long)N);
    t1 = seconds();
    RUPX_CHECK_EQ_INT(accept_flat(&p, headers[0], N, &kept, &last), RUPX_OK);
    t2 = seconds();
    RUPX_CHECK_EQ_INT((long)kept, (long)N);
    RUPX_CHECK(last && memcmp(last->ce.hash, rupx_cs_tip(&a)->ce.hash, 32) == 0);
    RUPX_CHECK_EQ_INT((long)p.best_header->ce.height, (long)N);
    RUPX_CHECK(memcmp(p.best_header->ce.hash, s.best_header->ce.hash, 32) == 0);
    printf("  %d headers: %.2f s on 1 thread, %.2f s on 4 (includes building the RandomX cache)\n", N, t1 - t0, t2 - t1);
    /* The same batch again: all already known, nothing new, no error. */
    RUPX_CHECK_EQ_INT(accept_flat(&p, headers[0], N, &kept, &last), RUPX_OK);
    RUPX_CHECK_EQ_INT((long)kept, (long)N);
    rupx_cs_close(&s);
    rupx_cs_close(&p);
}

/* Throughput once the RandomX cache exists (it is built once per seed key, ~every 2,048 blocks). */
RUPX_TEST(test_throughput) {
    unsigned th[3] = {1, 4, 8};
    int k;
    for (k = 0; k < 3; k++) {
        rupx_chainstate c;
        rupx_node_entry *last;
        size_t kept;
        double t0, t1;
        open_cs(&c, 4, th[k]);
        RUPX_CHECK_EQ_INT(accept_flat(&c, headers[0], 20, &kept, &last), RUPX_OK); /* builds the cache */
        t0 = seconds();
        RUPX_CHECK_EQ_INT(accept_flat(&c, headers[20], N - 20, &kept, &last), RUPX_OK);
        t1 = seconds();
        printf("  %u thread%s: %.0f headers/s\n", th[k], th[k] == 1 ? "" : "s", (N - 20) / (t1 - t0));
        rupx_cs_close(&c);
        { char cmd[400]; snprintf(cmd, sizeof cmd, "rm -rf '%s'", dirs[4]); if (system(cmd)) {} }
    }
}

RUPX_TEST(test_bad_pow_stops_there) {
    static uint8_t bad[N][RUPX_HEADER_LEN];
    rupx_chainstate c;
    rupx_node_entry *last;
    size_t kept;
    uint8_t key[32], pow[32];
    rupx_u256 target;
    rupx_block_header h;
    rupx_reader r;
    memcpy(bad, headers, sizeof bad);
    /* Header 150 with a nonce whose RandomX hash misses the target (regtest's target is easy, so
     * search for one rather than assume). */
    rupx_cs_seed_key(rupx_cs_at(&a, 149), 150, key);
    rupx_reader_init(&r, bad[149], RUPX_HEADER_LEN);
    rupx_header_read(&r, &h);
    rupx_compact_decode(h.target, &target);
    do {
        bad[149][80]++;
        rupx_pow_hash(key, 32, bad[149], RUPX_HEADER_CORE_LEN, pow);
    } while (rupx_pow_meets_target(pow, &target));
    open_cs(&c, 3, 4);
    RUPX_CHECK_EQ_INT(accept_flat(&c, bad[0], N, &kept, &last), RUPX_ERR_BAD_POW);
    RUPX_CHECK_EQ_INT((long)kept, 149L);
    RUPX_CHECK_EQ_INT((long)c.best_header->ce.height, 149L);
    RUPX_CHECK(last && last->ce.height == 149);
    /* The honest headers still go in afterwards: the forged one had another hash. */
    RUPX_CHECK_EQ_INT(accept_flat(&c, headers[0], N, &kept, &last), RUPX_OK);
    RUPX_CHECK_EQ_INT((long)c.best_header->ce.height, (long)N);
    rupx_cs_close(&c);
    /* Restart: every accepted header was saved as it went, so sync resumes from 300. */
    open_cs(&c, 3, 4);
    RUPX_CHECK_EQ_INT((long)c.best_header->ce.height, (long)N);
    rupx_cs_close(&c);
}

RUPX_TEST(test_bad_target_stops_there) {
    static uint8_t bad[N][RUPX_HEADER_LEN];
    rupx_chainstate d;
    rupx_node_entry *last;
    size_t kept;
    memcpy(bad, headers, sizeof bad);
    bad[40][76] ^= 0x01; /* header 41's target field */
    open_cs(&d, 4, 4);
    RUPX_CHECK_EQ_INT(accept_flat(&d, bad[0], N, &kept, &last), RUPX_ERR_BAD_TARGET);
    RUPX_CHECK_EQ_INT((long)kept, 40L);
    RUPX_CHECK_EQ_INT((long)d.best_header->ce.height, 40L);
    rupx_cs_close(&d);
}

/* SPEC.md §4.4 context rules on header 41: unknown parent, timestamp not after the median of the
 * past, timestamp too far ahead of the node's clock. Each stops the batch there. */
RUPX_TEST(test_header_context_rules) {
    static uint8_t bad[N][RUPX_HEADER_LEN];
    static const struct { int field, err; } cases[] = {
        {4, RUPX_ERR_BAD_PREV}, {68, RUPX_ERR_TIME_TOO_OLD}, {69, RUPX_ERR_TIME_TOO_NEW}};
    size_t k;
    for (k = 0; k < sizeof cases / sizeof cases[0]; k++) {
        rupx_chainstate d;
        rupx_node_entry *last;
        size_t kept;
        char cmd[400];
        snprintf(cmd, sizeof cmd, "rm -rf '%s'", dirs[4]); /* earlier tests left headers there */
        if (system(cmd)) {}
        memcpy(bad, headers, sizeof bad);
        if (cases[k].field == 4) bad[40][4] ^= 0x01;                       /* prev_hash */
        else if (cases[k].field == 68) memset(bad[40] + 68, 0, 8);         /* timestamp 0 */
        else bad[40][68 + 5] = 0x7f;                                       /* timestamp ~2^62 */
        open_cs(&d, 4, 4);
        RUPX_CHECK_EQ_INT(accept_flat(&d, bad[0], N, &kept, &last), cases[k].err);
        RUPX_CHECK_EQ_INT((long)kept, 40L);
        rupx_cs_close(&d);
    }
}

int main(void) {
    const char *tmp = getenv("TMPDIR") ? getenv("TMPDIR") : ".";
    uint8_t msg[32] = {0}, sig[64], sk[32];
    char cmd[1600];
    int i, j;
    for (i = 0; i < 5; i++) snprintf(dirs[i], sizeof dirs[i], "%s/rupx_hp%d_%d", tmp, i, (int)getpid());
    memset(sk, 0x0c, 32);
    rupx_schnorr_sign(sig, pk, msg, sk, NULL);
    open_cs(&a, 0, 1);
    for (i = 0; i < N; i++)
        if (mine(&a) != RUPX_OK) return 1;
    for (i = 1; i <= N; i++) memcpy(headers[i - 1], rupx_cs_at(&a, (uint32_t)i)->header, RUPX_HEADER_LEN);
    RUPX_RUN(test_parallel_matches_serial);
    if (getenv("RUPX_BENCH")) RUPX_RUN(test_throughput); /* a measurement, not a check: opt in */
    RUPX_RUN(test_bad_pow_stops_there);
    RUPX_RUN(test_bad_target_stops_there);
    RUPX_RUN(test_header_context_rules);
    rupx_cs_close(&a);
    j = snprintf(cmd, sizeof cmd, "rm -rf");
    for (i = 0; i < 5; i++) j += snprintf(cmd + j, sizeof cmd - (size_t)j, " '%s'", dirs[i]);
    if (system(cmd) != 0) fprintf(stderr, "cleanup failed\n");
    return RUPX_TEST_RESULT();
}
