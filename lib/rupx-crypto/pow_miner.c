/* Multi-threaded RandomX mining (T076). Host only. */
#define _POSIX_C_SOURCE 200809L
#include <pthread.h>
#include <stdlib.h>
#include <string.h>

#include "randomx.h"
#include "rupx/pow.h"

#define MAX_THREADS 256

struct rupx_pow_miner {
    randomx_cache *cache;
    randomx_dataset *dataset; /* NULL in light mode */
    randomx_vm *vm[MAX_THREADS];
    unsigned threads;
};

typedef struct {
    randomx_dataset *ds;
    randomx_cache *cache;
    unsigned long start, count;
} init_job;

static void *init_part(void *p) {
    init_job *j = p;
    randomx_init_dataset(j->ds, j->cache, j->start, j->count);
    return NULL;
}

rupx_pow_miner *rupx_pow_miner_create(const uint8_t *key, size_t key_len, unsigned threads, int want_fast) {
    rupx_pow_miner *m = calloc(1, sizeof *m);
    randomx_flags flags = randomx_get_flags();
    unsigned i;
    if (!m) return NULL;
    if (threads < 1) threads = 1;
    if (threads > MAX_THREADS) threads = MAX_THREADS;
    m->threads = threads;
    if (!(m->cache = randomx_alloc_cache(flags)) && !(m->cache = randomx_alloc_cache(RANDOMX_FLAG_DEFAULT))) goto fail;
    randomx_init_cache(m->cache, key, key_len);
    if (want_fast && (m->dataset = randomx_alloc_dataset(RANDOMX_FLAG_DEFAULT))) {
        unsigned long items = randomx_dataset_item_count(), per = items / threads;
        pthread_t tid[MAX_THREADS];
        init_job jobs[MAX_THREADS];
        for (i = 0; i < threads; i++) {
            jobs[i].ds = m->dataset;
            jobs[i].cache = m->cache;
            jobs[i].start = i * per;
            jobs[i].count = i + 1 == threads ? items - i * per : per;
            if (pthread_create(&tid[i], NULL, init_part, &jobs[i]) != 0) init_part(&jobs[i]), tid[i] = 0;
        }
        for (i = 0; i < threads; i++)
            if (tid[i]) pthread_join(tid[i], NULL);
        flags |= RANDOMX_FLAG_FULL_MEM;
    }
    for (i = 0; i < threads; i++) {
        m->vm[i] = randomx_create_vm(flags, m->cache, m->dataset);
        if (!m->vm[i]) m->vm[i] = randomx_create_vm(m->dataset ? RANDOMX_FLAG_FULL_MEM : RANDOMX_FLAG_DEFAULT, m->cache, m->dataset);
        if (!m->vm[i]) goto fail;
    }
    return m;
fail:
    rupx_pow_miner_free(m);
    return NULL;
}

int rupx_pow_miner_is_fast(const rupx_pow_miner *m) {
    return m->dataset != NULL;
}

unsigned rupx_pow_miner_threads(const rupx_pow_miner *m) {
    return m->threads;
}

void rupx_pow_miner_hash(rupx_pow_miner *m, unsigned thread, const uint8_t *input, size_t len, uint8_t out[32]) {
    randomx_calculate_hash(m->vm[thread], input, len, out);
}

void rupx_pow_miner_free(rupx_pow_miner *m) {
    unsigned i;
    if (!m) return;
    for (i = 0; i < m->threads; i++)
        if (m->vm[i]) randomx_destroy_vm(m->vm[i]);
    if (m->dataset) randomx_release_dataset(m->dataset);
    if (m->cache) randomx_release_cache(m->cache);
    free(m);
}

typedef struct {
    rupx_pow_miner *m;
    unsigned idx;
    uint8_t core[88];
    const rupx_u256 *target;
    uint64_t max_tries;
    volatile int *stop;
    volatile int *found;
    uint8_t *result;
    pthread_mutex_t *lock;
} grind_job;

static void *grind_part(void *p) {
    grind_job *j = p;
    uint64_t nonce;
    uint8_t hash[32];
    int b;
    /* Thread idx tries nonces idx, idx + T, idx + 2T, ... */
    for (nonce = j->idx; nonce < j->max_tries && !*j->found && !*j->stop; nonce += j->m->threads) {
        for (b = 0; b < 8; b++) j->core[80 + b] = (uint8_t)(nonce >> (8 * b));
        rupx_pow_miner_hash(j->m, j->idx, j->core, 88, hash);
        if (rupx_pow_meets_target(hash, j->target)) {
            pthread_mutex_lock(j->lock);
            if (!*j->found) {
                *j->found = 1;
                memcpy(j->result, j->core, 88);
            }
            pthread_mutex_unlock(j->lock);
            break;
        }
    }
    return NULL;
}

int rupx_pow_grind(rupx_pow_miner *m, uint8_t header_core[88], const rupx_u256 *target, uint64_t max_tries,
                   volatile int *stop) {
    static volatile int never;
    grind_job jobs[MAX_THREADS];
    pthread_t tid[MAX_THREADS];
    pthread_mutex_t lock;
    volatile int found = 0;
    uint8_t result[88];
    unsigned i;
    pthread_mutex_init(&lock, NULL);
    for (i = 0; i < m->threads; i++) {
        jobs[i].m = m;
        jobs[i].idx = i;
        memcpy(jobs[i].core, header_core, 88);
        jobs[i].target = target;
        jobs[i].max_tries = max_tries;
        jobs[i].stop = stop ? stop : &never;
        jobs[i].found = &found;
        jobs[i].result = result;
        jobs[i].lock = &lock;
        if (pthread_create(&tid[i], NULL, grind_part, &jobs[i]) != 0) grind_part(&jobs[i]), tid[i] = 0;
    }
    for (i = 0; i < m->threads; i++)
        if (tid[i]) pthread_join(tid[i], NULL);
    pthread_mutex_destroy(&lock);
    if (found) memcpy(header_core, result, 88);
    return found;
}
