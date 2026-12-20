/* CPU miner over RPC (T058, T076): getblocktemplate -> grind on all threads -> submitblock.
 * The RandomX state is reused until the seed key changes; a template is abandoned as soon as the
 * node's tip moves (someone else found a block), so no work is wasted on stale blocks. */
#if defined(__APPLE__)
#define _DARWIN_C_SOURCE /* sysconf(_SC_NPROCESSORS_ONLN) */
#else
#define _POSIX_C_SOURCE 200809L
#endif
#include "mine.h"

#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

#include "json.h"
#include "miner.h"
#include "rupx/consensus.h"
#include "rupx/pow.h"
#include "rupx/os.h"

typedef struct {
    rupx_pow_miner *m;
    uint8_t core[88];
    rupx_u256 target;
    volatile int stop, done, found;
} grind_ctx;

static void *grind_thread(void *p) {
    grind_ctx *g = p;
    g->found = rupx_pow_grind(g->m, g->core, &g->target, UINT64_MAX, &g->stop);
    g->done = 1;
    return NULL;
}

static int tip_is(const uint8_t prev[32]) {
    const char *a[1] = {"getbestblockhash"};
    char *r = rupx_cli_call(1, a), *h = r ? rupx_json_str(r, "result", NULL) : NULL;
    uint8_t got[32];
    int same = !h || (rupx_unhex(h, got, 32) == 32 && memcmp(got, prev, 32) == 0); /* unreachable node: keep going */
    free(h);
    free(r);
    return same;
}

int rupx_cli_generate_mt(int n, const char *payout_hex, unsigned threads, int fast) {
    static uint8_t block[RUPX_MAX_BLOCK_SIZE];
    static char hex[2 * RUPX_MAX_BLOCK_SIZE + 1];
    rupx_pow_miner *m = NULL;
    uint8_t key[32] = {0};
    int mined = 0;
#ifdef _SC_NPROCESSORS_ONLN
    if (threads == 0) threads = (unsigned)sysconf(_SC_NPROCESSORS_ONLN);
#endif
    if (threads == 0) threads = 1;
    while (mined < n) {
        const char *tmpl_args[2], *submit_args[2];
        char *reply, *bhex, *shex, *sub;
        uint8_t seed[32];
        long len;
        grind_ctx g;
        pthread_t tid;
        uint32_t compact;
        int polls = 0;
        tmpl_args[0] = "getblocktemplate";
        tmpl_args[1] = payout_hex;
        if (!(reply = rupx_cli_call(2, tmpl_args))) {
            fprintf(stderr, "rupx-cli: cannot reach rupxd\n");
            break;
        }
        bhex = rupx_json_str(reply, "block", NULL);
        shex = rupx_json_str(reply, "seed", NULL);
        len = bhex ? rupx_unhex(bhex, block, sizeof block) : -1;
        if (len < 89 || !shex || rupx_unhex(shex, seed, 32) != 32) {
            fprintf(stderr, "rupx-cli: bad template: %s", reply);
            free(reply); free(bhex); free(shex);
            break;
        }
        free(reply); free(bhex); free(shex);
        if (!m || memcmp(seed, key, 32) != 0) { /* new seed key: rebuild RandomX state */
            rupx_pow_miner_free(m);
            memcpy(key, seed, 32);
            if (!(m = rupx_pow_miner_create(key, 32, threads, fast))) {
                fprintf(stderr, "rupx-cli: RandomX unavailable\n");
                break;
            }
            if (fast && !rupx_pow_miner_is_fast(m)) fprintf(stderr, "rupx-cli: not enough memory for fast mode; using light mode\n");
        }
        memset(&g, 0, sizeof g);
        g.m = m;
        memcpy(g.core, block, 88);
        compact = (uint32_t)block[76] | (uint32_t)block[77] << 8 | (uint32_t)block[78] << 16 | (uint32_t)block[79] << 24;
        if (rupx_compact_decode(compact, &g.target)) break;
        if (pthread_create(&tid, NULL, grind_thread, &g) != 0) break;
        while (!g.done) {
            struct timespec ts = {0, 100000000L};
            nanosleep(&ts, NULL);
            if (++polls % 20 == 0 && !tip_is(block + 4)) g.stop = 1; /* every 2 s: is our parent still the tip? */
        }
        pthread_join(tid, NULL);
        if (!g.found) continue; /* stale: fetch a fresh template */
        memcpy(block, g.core, 88);
        rupx_tohex(block, (size_t)len, hex);
        submit_args[0] = "submitblock";
        submit_args[1] = hex;
        if (!(sub = rupx_cli_call(2, submit_args))) break;
        fputs(sub, RUPX_OUT);
        if (!strstr(sub, "\"error\"")) mined++;
        free(sub);
    }
    rupx_pow_miner_free(m);
    return mined == n ? 0 : 1;
}

int rupx_cli_generate(int n, const char *payout_hex) {
    return rupx_cli_generate_mt(n, payout_hex, 1, 0);
}
