/* The mobile bridge: rupx-cli's code with its output captured in memory, and rupxd on a thread. */
#define _POSIX_C_SOURCE 200809L
#include "rupx_mobile.h"

#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "json.h"
#include "mine.h"
#include "node.h"
#include "rupx/block.h"
#include "rupx/consensus.h"
#include "rupx/pow.h"
#include "rupx/os.h"

static pthread_mutex_t call_lock = PTHREAD_MUTEX_INITIALIZER;

#ifdef _WIN32
/* No open_memstream on Windows: the output goes to a temporary file, deleted when closed ("D"). */
static FILE *out_open(void) {
    char dir[MAX_PATH], path[MAX_PATH];
    if (!GetTempPathA(sizeof dir, dir) || !GetTempFileNameA(dir, "rpx", 0, path)) return NULL;
    return fopen(path, "w+bD");
}

static char *out_close(FILE *f, size_t *len) {
    char *s = NULL;
    long n;
    *len = 0;
    if (fflush(f) == 0 && (n = ftell(f)) >= 0 && fseek(f, 0, SEEK_SET) == 0 && (s = malloc((size_t)n + 1))) {
        *len = fread(s, 1, (size_t)n, f);
        s[*len] = '\0';
    }
    fclose(f);
    return s;
}
#endif

char *rupx_call(int argc, const char *const *argv, const char *passphrase) {
    char *out = NULL, **args;
    size_t len = 0;
    int i, code;
    FILE *f;
    if (argc < 0 || !(args = calloc((size_t)argc + 2, sizeof *args))) return NULL;
    args[0] = (char *)"rupx-cli";
    for (i = 0; i < argc; i++) args[i + 1] = (char *)argv[i]; /* rupx_cli_main does not write to argv */
    pthread_mutex_lock(&call_lock);
#ifdef _WIN32
    if (!(f = out_open())) {
#else
    if (!(f = open_memstream(&out, &len))) {
#endif
        pthread_mutex_unlock(&call_lock);
        free(args);
        return NULL;
    }
    rupx_out = f;
    rupx_cli_passphrase = passphrase;
    code = rupx_cli_main(argc + 1, args);
    rupx_cli_passphrase = NULL;
    rupx_out = NULL;
#ifdef _WIN32
    out = out_close(f, &len);
#else
    fclose(f);
#endif
    pthread_mutex_unlock(&call_lock);
    free(args);
    if (out && len == 0 && code != 0) {
        free(out);
        if (!(out = malloc(48))) return NULL;
        snprintf(out, 48, "{\"error\":\"FAILED\",\"exit\":%d}\n", code);
    }
    return out;
}

static pthread_t node_thread;
static pthread_mutex_t node_lock = PTHREAD_MUTEX_INITIALIZER;
static int node_state; /* 0 never started or joined, 1 running, 2 returned */
static int node_code;
static char **node_args;
static int node_argc;

static void *node_main(void *arg) {
    int code;
    (void)arg;
    code = rupxd_main(node_argc, node_args);
    pthread_mutex_lock(&node_lock);
    node_code = code;
    node_state = 2;
    pthread_mutex_unlock(&node_lock);
    return NULL;
}

static void free_args(void) {
    int i;
    for (i = 0; node_args && i < node_argc; i++) free(node_args[i]);
    free(node_args);
    node_args = NULL;
    node_argc = 0;
}

int rupx_node_start(int argc, const char *const *argv) {
    int i, ok = 1;
    pthread_mutex_lock(&node_lock);
    if (node_state == 1) { pthread_mutex_unlock(&node_lock); return -1; }
    if (node_state == 2) { pthread_join(node_thread, NULL); node_state = 0; }
    free_args();
    if (argc < 0 || !(node_args = calloc((size_t)argc + 3, sizeof *node_args))) ok = 0;
    for (i = 0; ok && i <= argc; i++) ok = (node_args[i] = strdup(i ? argv[i - 1] : "rupxd")) != NULL;
    if (ok) ok = (node_args[i++] = strdup("-nosignals")) != NULL; /* the app (JVM, Android) keeps its own signal handlers */
    node_argc = ok ? argc + 2 : i; /* free_args frees exactly what was copied */
    if (!ok || pthread_create(&node_thread, NULL, node_main, NULL) != 0) {
        free_args();
        pthread_mutex_unlock(&node_lock);
        return -1;
    }
    node_state = 1;
    pthread_mutex_unlock(&node_lock);
    return 0;
}

int rupx_node_running(int *code) {
    int running;
    pthread_mutex_lock(&node_lock);
    running = node_state == 1;
    if (node_state == 2) {
        pthread_join(node_thread, NULL);
        node_state = 0;
    }
    if (code) *code = node_code;
    pthread_mutex_unlock(&node_lock);
    return running;
}

/* ---------- the app's miner: like rupx-cli generate, but stoppable and counting its hashes ---------- */

#define MINE_MAX_THREADS 16

static struct {
    pthread_mutex_t lock;
    pthread_t thread;
    int state; /* 0 idle, 1 running, 2 returned and not yet joined */
    volatile int stop;
    unsigned threads;
    char rpc[600], payout[65];
    uint64_t hashes; /* __atomic: every worker adds to it */
    uint64_t accepted;
    int error;
} mine = {PTHREAD_MUTEX_INITIALIZER, 0, 0, 0, 0, {0}, {0}, 0, 0, 0};

typedef struct {
    rupx_pow_miner *m;
    unsigned idx, n;
    uint8_t core[88];
    const rupx_u256 *target;
    volatile int *halt, *found;
    uint8_t *result;
    pthread_mutex_t *lock;
    pthread_cond_t *wake;
} mine_job;

static void set_error(int e) {
    pthread_mutex_lock(&mine.lock);
    mine.error = e;
    pthread_mutex_unlock(&mine.lock);
}

static void nap_ms(long ms) {
    struct timespec ts = {ms / 1000, (ms % 1000) * 1000000L};
    nanosleep(&ts, NULL);
}

/* Thread idx tries nonces idx, idx + n, idx + 2n, ... (as rupx_pow_grind does). */
static void *mine_worker(void *p) {
    mine_job *j = p;
    uint64_t nonce;
    uint8_t hash[32];
    int b;
    for (nonce = j->idx; !*j->halt && !*j->found; nonce += j->n) {
        for (b = 0; b < 8; b++) j->core[80 + b] = (uint8_t)(nonce >> (8 * b));
        rupx_pow_miner_hash(j->m, j->idx, j->core, 88, hash);
        __atomic_add_fetch(&mine.hashes, 1, __ATOMIC_RELAXED);
        if (rupx_pow_meets_target(hash, j->target)) {
            pthread_mutex_lock(j->lock);
            if (!*j->found) {
                *j->found = 1;
                memcpy(j->result, j->core, 88);
                pthread_cond_signal(j->wake); /* the controller submits at once, not at its next check */
            }
            pthread_mutex_unlock(j->lock);
        }
    }
    return NULL;
}

static int tip_is(const uint8_t prev[32]) {
    const char *a[1] = {"getbestblockhash"};
    char *r = rupx_rpc_call(mine.rpc, 1, a), *h = r ? rupx_json_str(r, "result", NULL) : NULL;
    uint8_t got[32];
    int same = !h || (rupx_unhex(h, got, 32) == 32 && memcmp(got, prev, 32) == 0); /* node gone: finish this try */
    free(h);
    free(r);
    return same;
}

static void *mine_main(void *arg) {
    static uint8_t block[RUPX_MAX_BLOCK_SIZE];
    static char hex[2 * RUPX_MAX_BLOCK_SIZE + 1];
    static mine_job jobs[MINE_MAX_THREADS];
    pthread_t tid[MINE_MAX_THREADS];
    pthread_mutex_t found_lock = PTHREAD_MUTEX_INITIALIZER;
    pthread_cond_t wake = PTHREAD_COND_INITIALIZER;
    rupx_pow_miner *m = NULL;
    uint8_t key[32] = {0}, result[88];
    (void)arg;
    while (!mine.stop) {
        const char *ta[2] = {"getblocktemplate", mine.payout}, *sa[2] = {"submitblock", hex};
        char *reply = rupx_rpc_call(mine.rpc, 2, ta), *bhex, *shex, *sub;
        uint8_t seed[32];
        rupx_u256 target;
        volatile int halt = 0, found = 0;
        unsigned i, started = 0;
        long len;
        int polls = 0;
        if (!reply) { set_error(1); nap_ms(1000); continue; }
        bhex = rupx_json_str(reply, "block", NULL);
        shex = rupx_json_str(reply, "seed", NULL);
        len = bhex ? rupx_unhex(bhex, block, sizeof block) : -1;
        free(reply);
        if (len < 89 || !shex || rupx_unhex(shex, seed, 32) != 32 ||
            rupx_compact_decode((uint32_t)block[76] | (uint32_t)block[77] << 8 | (uint32_t)block[78] << 16 |
                                (uint32_t)block[79] << 24, &target)) {
            free(bhex); free(shex);
            set_error(2);
            nap_ms(2000);
            continue;
        }
        free(bhex); free(shex);
        if (!m || memcmp(seed, key, 32) != 0) { /* new seed key: rebuild the RandomX state */
            rupx_pow_miner_free(m);
            memcpy(key, seed, 32);
            if (!(m = rupx_pow_miner_create(key, 32, mine.threads, 0))) { set_error(3); break; }
        }
        set_error(0);
        for (i = 0; i < mine.threads; i++) {
            jobs[i] = (mine_job){m, i, mine.threads, {0}, &target, &halt, &found, result, &found_lock, &wake};
            memcpy(jobs[i].core, block, 88);
            if (pthread_create(&tid[i], NULL, mine_worker, &jobs[i]) != 0) break;
            started++;
        }
        pthread_mutex_lock(&found_lock);
        while (started && !found && !halt) { /* woken by a find, else every 100 ms for stop and tip checks */
            struct timespec until;
            clock_gettime(CLOCK_REALTIME, &until);
            until.tv_nsec += 100000000L;
            if (until.tv_nsec >= 1000000000L) { until.tv_sec++; until.tv_nsec -= 1000000000L; }
            pthread_cond_timedwait(&wake, &found_lock, &until);
            if (found) break;
            pthread_mutex_unlock(&found_lock);
            if (mine.stop || (++polls % 20 == 0 && !tip_is(block + 4))) halt = 1; /* every 2 s: still our parent? */
            pthread_mutex_lock(&found_lock);
        }
        pthread_mutex_unlock(&found_lock);
        halt = 1;
        for (i = 0; i < started; i++) pthread_join(tid[i], NULL);
        if (!started) { nap_ms(1000); continue; }
        if (!found) continue; /* stopped or stale: fresh template */
        memcpy(block, result, 88);
        rupx_tohex(block, (size_t)len, hex);
        if ((sub = rupx_rpc_call(mine.rpc, 2, sa))) {
            if (!strstr(sub, "\"error\"")) __atomic_add_fetch(&mine.accepted, 1, __ATOMIC_RELAXED);
            free(sub);
        }
    }
    rupx_pow_miner_free(m);
    pthread_mutex_lock(&mine.lock);
    mine.state = 2;
    pthread_mutex_unlock(&mine.lock);
    return NULL;
}

int rupx_mine_start(const char *rpc_path, const char *payout_hex, unsigned threads) {
    int r = -1;
    if (!rpc_path || !payout_hex || strlen(rpc_path) >= sizeof mine.rpc || strlen(payout_hex) != 64 || threads == 0)
        return -1;
    if (threads > MINE_MAX_THREADS) threads = MINE_MAX_THREADS;
    pthread_mutex_lock(&mine.lock);
    if (mine.state == 2) { pthread_join(mine.thread, NULL); mine.state = 0; }
    if (mine.state == 0) {
        strcpy(mine.rpc, rpc_path);
        strcpy(mine.payout, payout_hex);
        mine.threads = threads;
        mine.stop = 0;
        mine.error = 0;
        __atomic_store_n(&mine.hashes, 0, __ATOMIC_RELAXED);
        __atomic_store_n(&mine.accepted, 0, __ATOMIC_RELAXED);
        if (pthread_create(&mine.thread, NULL, mine_main, NULL) == 0) { mine.state = 1; r = 0; }
    }
    pthread_mutex_unlock(&mine.lock);
    return r;
}

void rupx_mine_stop(void) {
    int join;
    pthread_mutex_lock(&mine.lock);
    join = mine.state != 0;
    mine.stop = 1;
    pthread_mutex_unlock(&mine.lock);
    if (!join) return;
    pthread_join(mine.thread, NULL); /* the thread only touches state under the lock, then returns */
    pthread_mutex_lock(&mine.lock);
    mine.state = 0;
    pthread_mutex_unlock(&mine.lock);
}

void rupx_mine_status(uint64_t out[5]) {
    pthread_mutex_lock(&mine.lock);
    out[0] = mine.state == 1;
    out[2] = mine.threads;
    out[4] = (uint64_t)mine.error;
    pthread_mutex_unlock(&mine.lock);
    out[1] = __atomic_load_n(&mine.hashes, __ATOMIC_RELAXED);
    out[3] = __atomic_load_n(&mine.accepted, __ATOMIC_RELAXED);
}
