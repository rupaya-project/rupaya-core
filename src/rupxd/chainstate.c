#define _POSIX_C_SOURCE 200809L
#include "chainstate.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>

#include "genesis.h"
#include "rupx/os.h"
#include "rupx/consensus.h"
#include "rupx/error.h"
#include "rupx/hash.h"
#include "rupx/auxpow.h"
#include "rupx/pow.h"

#include <pthread.h>
#include "rupx/silentpay.h"

#define POOL_TXS 25000   /* a 1 MB block holds fewer: the smallest transaction is > 40 bytes */
#define POOL_IO 30000    /* inputs/outputs are >= 34 bytes each */
#define PREV(e) ((rupx_node_entry *)(e)->ce.prev)
#define INDEX_VAL_LEN (RUPX_HEADER_LEN + 1 + 8 + 4)

static const uint8_t TIP_KEY[32] = {'t', 'i', 'p'}; /* meta key for the active tip hash */

static uint64_t wall_clock(void) {
    return (uint64_t)time(NULL);
}

/* ---- skip list (as in Bitcoin Core's CBlockIndex::GetAncestor) ---- */
static uint32_t invert_lowest_one(uint32_t n) { return n & (n - 1); }
static uint32_t skip_height(uint32_t h) {
    if (h < 2) return 0;
    return (h & 1) ? invert_lowest_one(invert_lowest_one(h - 1)) + 1 : invert_lowest_one(h);
}

rupx_node_entry *rupx_cs_ancestor(rupx_node_entry *e, uint32_t height) {
    uint32_t hw;
    if (!e || height > e->ce.height) return NULL;
    hw = e->ce.height;
    while (hw > height) {
        uint32_t hs = skip_height(hw), hsp = skip_height(hw - 1);
        if (e->skip && (hs == height || (hs > height && !(hsp + 2 < hs && hsp >= height)))) {
            e = e->skip;
            hw = hs;
        } else {
            e = PREV(e);
            hw--;
        }
    }
    return e;
}

/* ---- hash table ---- */
static size_t bucket_of(const rupx_chainstate *cs, const uint8_t hash[32]) {
    uint64_t k;
    memcpy(&k, hash, 8);
    return (size_t)(k & (cs->nbuckets - 1));
}

rupx_node_entry *rupx_cs_find(const rupx_chainstate *cs, const uint8_t hash[32]) {
    rupx_node_entry *e;
    for (e = cs->buckets[bucket_of(cs, hash)]; e; e = e->hnext)
        if (memcmp(e->ce.hash, hash, 32) == 0) return e;
    return NULL;
}

static int insert(rupx_chainstate *cs, rupx_node_entry *e) {
    size_t b;
    if (cs->count >= cs->nbuckets) { /* grow ×2 and rehash */
        size_t i, n = cs->nbuckets * 2;
        rupx_node_entry **nb = calloc(n, sizeof *nb);
        if (!nb) return RUPX_ERR_IO;
        for (i = 0; i < cs->nbuckets; i++)
            while (cs->buckets[i]) {
                rupx_node_entry *x = cs->buckets[i];
                uint64_t k;
                cs->buckets[i] = x->hnext;
                memcpy(&k, x->ce.hash, 8);
                x->hnext = nb[k & (n - 1)];
                nb[k & (n - 1)] = x;
            }
        free(cs->buckets);
        cs->buckets = nb;
        cs->nbuckets = n;
    }
    b = bucket_of(cs, e->ce.hash);
    e->hnext = cs->buckets[b];
    cs->buckets[b] = e;
    cs->count++;
    return RUPX_OK;
}

rupx_node_entry *rupx_cs_tip(const rupx_chainstate *cs) {
    return cs->active[cs->tip_height];
}

rupx_node_entry *rupx_cs_at(const rupx_chainstate *cs, uint32_t height) {
    return height <= cs->tip_height ? cs->active[height] : NULL;
}

static int set_active(rupx_chainstate *cs, uint32_t height, rupx_node_entry *e) {
    if (height >= cs->active_cap) {
        size_t n = cs->active_cap ? cs->active_cap * 2 : 1024;
        rupx_node_entry **na;
        while (n <= height) n *= 2;
        if (!(na = realloc(cs->active, n * sizeof *na))) return RUPX_ERR_IO;
        cs->active = na;
        cs->active_cap = n;
    }
    cs->active[height] = e;
    cs->tip_height = height;
    return RUPX_OK;
}

/* ---- index persistence ---- */
static int persist_entry(rupx_chainstate *cs, MDB_txn *txn, const rupx_node_entry *e) {
    uint8_t v[INDEX_VAL_LEN + 2 + RUPX_AUXPOW_MAX];
    rupx_writer w;
    rupx_writer_init(&w, v, sizeof v);
    rupx_write_raw(&w, e->header, RUPX_HEADER_LEN);
    rupx_write_u8(&w, e->status);
    rupx_write_u64(&w, e->offset);
    rupx_write_u32(&w, e->len);
    if (e->auxpow) rupx_write_bytes(&w, e->auxpow, e->auxpow_len); /* §5.5 proof, kept with its header */
    return rupx_db_put(&cs->db, txn, cs->db.index, e->ce.hash, v, w.len);
}

static int persist_entry_now(rupx_chainstate *cs, const rupx_node_entry *e) {
    MDB_txn *txn;
    int err;
    if ((err = rupx_db_begin(&cs->db, 1, &txn))) return err;
    if ((err = persist_entry(cs, txn, e))) {
        rupx_db_abort(txn);
        return err;
    }
    return rupx_db_commit(txn);
}

static rupx_node_entry *new_entry(const uint8_t header[RUPX_HEADER_LEN]) {
    rupx_node_entry *e = calloc(1, sizeof *e);
    rupx_reader r;
    rupx_block_header h;
    if (!e) return NULL;
    memcpy(e->header, header, RUPX_HEADER_LEN);
    rupx_reader_init(&r, e->header, RUPX_HEADER_LEN);
    rupx_header_read(&r, &h);
    rupx_block_hash(&h, e->ce.hash);
    e->ce.target = h.target;
    e->timestamp = h.timestamp;
    e->seed_first = UINT32_MAX;
    return e;
}

static int set_auxpow(rupx_node_entry *e, const uint8_t *aux, size_t len) {
    if (!aux) return RUPX_OK;
    if (len < 32 || len > RUPX_AUXPOW_MAX || !(e->auxpow = malloc(len))) return RUPX_ERR_IO;
    memcpy(e->auxpow, aux, len);
    e->auxpow_len = (uint16_t)len;
    return RUPX_OK;
}

static void link_entry(rupx_node_entry *e, rupx_node_entry *prev) {
    e->ce.prev = prev ? &prev->ce : NULL;
    e->ce.height = prev ? prev->ce.height + 1 : 0;
    e->skip = prev ? rupx_cs_ancestor(prev, skip_height(e->ce.height)) : NULL;
    rupx_chain_add_work(&e->ce);
}

/* ---- consensus helpers over the index ---- */
uint64_t rupx_cs_mtp(rupx_node_entry *e) {
    uint64_t ts[RUPX_MTP_WINDOW];
    size_t n = 0, i;
    rupx_node_entry *x;
    for (x = e; x && n < RUPX_MTP_WINDOW; x = PREV(x)) n++;
    for (x = e, i = n; i-- > 0; x = PREV(x)) ts[i] = x->timestamp;
    return rupx_mtp(ts, (uint32_t)(n - 1));
}

uint32_t rupx_cs_next_target(const rupx_chainstate *cs, rupx_node_entry *prev) {
    uint64_t ts[RUPX_LWMA_N + 1];
    uint32_t tg[RUPX_LWMA_N + 1];
    size_t n = 0, i;
    rupx_node_entry *x;
    if (cs->net == RUPX_NET_REGTEST) return cs->pow_limit; /* §5.3: regtest never retargets */
    for (x = prev; x && n < RUPX_LWMA_N + 1; x = PREV(x)) n++;
    for (x = prev, i = n; i-- > 0; x = PREV(x)) {
        ts[i] = x->timestamp;
        tg[i] = x->ce.target;
    }
    return rupx_lwma_next(ts, tg, n, cs->pow_limit);
}

void rupx_cs_seed_key(rupx_node_entry *prev, uint32_t height, uint8_t key[32]) {
    memcpy(key, rupx_cs_ancestor(prev, rupx_seed_height(height))->ce.hash, 32);
}

/* ---- headers (§4.4 steps 1–3) ---- */

/* §5.5 step 6: the height at which e's seed was first used on e's branch (cached). */
static uint32_t seed_first_of(rupx_node_entry *e);

static uint32_t nearest_first(rupx_node_entry *prev, uint32_t height, const uint8_t seed[32]) {
    rupx_node_entry *p;
    uint32_t k;
    for (p = prev, k = 0; p && k < RUPX_AUXPOW_SEED_CAP; p = PREV(p), k++)
        if (p->auxpow && memcmp(p->auxpow + p->auxpow_len - 32, seed, 32) == 0) return seed_first_of(p);
    return height;
}

static uint32_t seed_first_of(rupx_node_entry *e) {
    if (e->seed_first == UINT32_MAX)
        e->seed_first = nearest_first(PREV(e), e->ce.height, e->auxpow + e->auxpow_len - 32);
    return e->seed_first;
}

/* §5.4 / §5.5: the RandomX key and input for a header extending prev, checking a merge-mining
 * proof (steps 1-4 and 6) on the way. in must hold RUPX_MONERO_BLOB_MAX bytes. */
static int pow_input(rupx_chainstate *cs, rupx_node_entry *prev, const rupx_block_header *h, const uint8_t *aux,
                     size_t alen, uint8_t key[32], uint8_t *in, size_t *in_len) {
    uint8_t hash[32];
    uint32_t height = prev->ce.height + 1;
    int err;
    if (h->pow_type == 0) {
        rupx_cs_seed_key(prev, height, key);
        memcpy(in, h->core, RUPX_HEADER_CORE_LEN);
        *in_len = RUPX_HEADER_CORE_LEN;
        return RUPX_OK;
    }
    if (!aux) return RUPX_ERR_AUXPOW_FORMAT;
    rupx_block_hash(h, hash);
    if ((err = rupx_auxpow_check(aux, alen, hash, rupx_cs_at(cs, 0)->ce.hash, in, in_len, key))) return err;
    if (height - nearest_first(prev, height, key) > RUPX_AUXPOW_SEED_CAP) return RUPX_ERR_AUXPOW_SEED;
    return RUPX_OK;
}

int rupx_cs_accept_header(rupx_chainstate *cs, const uint8_t header[RUPX_HEADER_LEN], rupx_node_entry **out) {
    return rupx_cs_accept_header_aux(cs, header, NULL, 0, out);
}

int rupx_cs_accept_header_aux(rupx_chainstate *cs, const uint8_t header[RUPX_HEADER_LEN], const uint8_t *aux,
                              size_t alen, rupx_node_entry **out) {
    rupx_reader r;
    rupx_block_header h;
    rupx_node_entry *prev, *e;
    uint8_t hash[32], key[32], pow[32], in[RUPX_MONERO_BLOB_MAX];
    size_t in_len;
    rupx_u256 target;
    int err;

    rupx_reader_init(&r, header, RUPX_HEADER_LEN);
    rupx_header_read(&r, &h);
    if (h.pow_type > 1 || (h.pow_type == 1) != (aux != NULL)) return RUPX_ERR_POW_TYPE;
    rupx_block_hash(&h, hash);
    if ((e = rupx_cs_find(cs, hash))) {
        *out = e;
        return (e->status & RUPX_ENTRY_FAILED) ? RUPX_ERR_BAD_PREV : RUPX_OK;
    }
    if (!(prev = rupx_cs_find(cs, h.prev_hash)) || (prev->status & RUPX_ENTRY_FAILED)) return RUPX_ERR_BAD_PREV;
    if (h.timestamp <= rupx_cs_mtp(prev)) return RUPX_ERR_TIME_TOO_OLD;
    if (h.timestamp > cs->now() + RUPX_FUTURE_TIME_LIMIT) return RUPX_ERR_TIME_TOO_NEW;
    if (h.target != rupx_cs_next_target(cs, prev)) return RUPX_ERR_BAD_TARGET;
    if (rupx_compact_decode(h.target, &target) != RUPX_OK) return RUPX_ERR_BAD_TARGET;
    if ((err = pow_input(cs, prev, &h, aux, alen, key, in, &in_len))) return err;
    if (rupx_pow_hash(key, 32, in, in_len, pow) != 0) return RUPX_ERR_IO;
    if (!rupx_pow_meets_target(pow, &target)) return RUPX_ERR_BAD_POW;

    if (!(e = new_entry(header))) return RUPX_ERR_IO;
    if (set_auxpow(e, aux, alen)) { free(e); return RUPX_ERR_IO; }
    link_entry(e, prev);
    e->status = RUPX_ENTRY_HEADER;
    if (insert(cs, e) || persist_entry_now(cs, e)) return RUPX_ERR_IO;
    if (rupx_chain_better(&e->ce, &cs->best_header->ce)) cs->best_header = e;
    *out = e;
    return RUPX_OK;
}

size_t rupx_cs_wire_header(const rupx_node_entry *e, uint8_t *out, size_t cap) {
    rupx_writer w;
    rupx_writer_init(&w, out, cap);
    rupx_write_raw(&w, e->header, RUPX_HEADER_LEN);
    if (e->auxpow) rupx_write_bytes(&w, e->auxpow, e->auxpow_len);
    return w.err ? 0 : w.len;
}

int rupx_cs_read_wire_header(rupx_reader *r, const uint8_t **header, const uint8_t **aux, size_t *alen) {
    if (rupx_reader_remaining(r) < RUPX_HEADER_LEN) return r->err = RUPX_ERR_TRUNCATED;
    *header = r->data + r->pos;
    r->pos += RUPX_HEADER_LEN;
    *aux = NULL;
    *alen = 0;
    if ((*header)[RUPX_HEADER_LEN - 1] == 1) return rupx_read_bytes(r, RUPX_AUXPOW_MAX, aux, alen);
    return RUPX_OK;
}

/* ---- many headers at once, proof of work on every core (T114, research.md R-11) ---- */
#define RUPX_ENTRY_PENDING 8 /* linked for this batch's checks only: not persisted, never best */
#define PARALLEL_MIN 16      /* below this, a thread pool costs more than it saves */

typedef struct {
    rupx_pow_miner *m;
    unsigned thread, threads;
    rupx_node_entry **e;
    const uint8_t (*keys)[32];
    const uint8_t (*in)[RUPX_MONERO_BLOB_MAX]; /* what to hash: header core, or the Monero blob (§5.5) */
    const size_t *in_len;
    size_t lo, hi;           /* entries [lo, hi) share a key */
    uint8_t *ok;
    const rupx_u256 *targets;
} pow_job;

static void *pow_worker(void *arg) {
    pow_job *j = arg;
    size_t i;
    for (i = j->lo + j->thread; i < j->hi; i += j->threads) {
        uint8_t pow[32];
        if (!j->e[i]) continue;
        rupx_pow_miner_hash(j->m, j->thread, j->in[i], j->in_len[i], pow);
        j->ok[i] = (uint8_t)rupx_pow_meets_target(pow, &j->targets[i]);
    }
    return NULL;
}

/* Hash entries [lo, hi) (one key) on all threads with a miner kept for that key. */
static int pow_run(rupx_chainstate *cs, rupx_node_entry **e, const uint8_t (*keys)[32],
                   const uint8_t (*in)[RUPX_MONERO_BLOB_MAX], const size_t *in_len, const rupx_u256 *targets,
                   uint8_t *ok, size_t lo, size_t hi) {
    pthread_t th[64];
    pow_job jobs[64];
    unsigned t, threads = cs->verify_threads ? cs->verify_threads : 1;
    if (threads > 64) threads = 64;
    if (!cs->hdr_miner || memcmp(cs->hdr_miner_key, keys[lo], 32) != 0) {
        if (cs->hdr_miner) rupx_pow_miner_free(cs->hdr_miner);
        if (!(cs->hdr_miner = rupx_pow_miner_create(keys[lo], 32, threads, 0))) { /* no memory: one core */
            size_t i;
            for (i = lo; i < hi; i++) {
                uint8_t pow[32];
                if (!e[i]) continue;
                if (rupx_pow_hash(keys[i], 32, in[i], in_len[i], pow) != 0) return RUPX_ERR_IO;
                ok[i] = (uint8_t)rupx_pow_meets_target(pow, &targets[i]);
            }
            return RUPX_OK;
        }
        memcpy(cs->hdr_miner_key, keys[lo], 32);
    }
    threads = rupx_pow_miner_threads(cs->hdr_miner);
    for (t = 0; t < threads; t++) {
        jobs[t].m = cs->hdr_miner;
        jobs[t].thread = t;
        jobs[t].threads = threads;
        jobs[t].e = e;
        jobs[t].keys = keys;
        jobs[t].in = in;
        jobs[t].in_len = in_len;
        jobs[t].lo = lo;
        jobs[t].hi = hi;
        jobs[t].ok = ok;
        jobs[t].targets = targets;
        if (t && pthread_create(&th[t], NULL, pow_worker, &jobs[t]) != 0) return RUPX_ERR_IO;
    }
    pow_worker(&jobs[0]);
    for (t = 1; t < threads; t++) pthread_join(th[t], NULL);
    return RUPX_OK;
}

int rupx_cs_accept_headers(rupx_chainstate *cs, const uint8_t *const *headers, const uint8_t *const *auxpows,
                           const size_t *auxpow_lens, size_t n, size_t *accepted, rupx_node_entry **last) {
    rupx_node_entry **e, **seen;
    uint8_t (*keys)[32], *ok, (*in)[RUPX_MONERO_BLOB_MAX];
    size_t *in_len;
    rupx_u256 *targets;
    size_t i, j, checked = 0;
    int err = RUPX_OK, err2;
    *accepted = 0;
    *last = NULL;
    if (n < PARALLEL_MIN || cs->verify_threads <= 1) { /* one at a time, as before */
        for (i = 0; i < n; i++) {
            if ((err = rupx_cs_accept_header_aux(cs, headers[i], auxpows[i], auxpow_lens[i], last))) return err;
            (*accepted)++;
        }
        return RUPX_OK;
    }
    e = calloc(n, sizeof *e);
    seen = calloc(n, sizeof *seen);
    keys = malloc(n * sizeof *keys);
    targets = malloc(n * sizeof *targets);
    ok = calloc(n, 1);
    in = malloc(n * sizeof *in);
    in_len = malloc(n * sizeof *in_len);
    if (!e || !seen || !keys || !targets || !ok || !in || !in_len) { err = RUPX_ERR_IO; goto out; }
    /* 1. In order: everything but the hash (time, target, seed key), linking each header so the
     *    next can be checked against it. */
    for (i = 0; i < n; i++) {
        rupx_reader r;
        rupx_block_header h;
        uint8_t hash[32];
        rupx_node_entry *prev, *known;
        const uint8_t *hd = headers[i];
        rupx_reader_init(&r, hd, RUPX_HEADER_LEN);
        rupx_header_read(&r, &h);
        if (h.pow_type > 1 || (h.pow_type == 1) != (auxpows[i] != NULL)) { err = RUPX_ERR_POW_TYPE; break; }
        rupx_block_hash(&h, hash);
        if ((known = rupx_cs_find(cs, hash))) {
            if (known->status & RUPX_ENTRY_FAILED) { err = RUPX_ERR_BAD_PREV; break; }
            seen[i] = known; /* already have it: a link for what follows */
            continue;
        }
        if (!(prev = rupx_cs_find(cs, h.prev_hash)) || (prev->status & RUPX_ENTRY_FAILED)) { err = RUPX_ERR_BAD_PREV; break; }
        if (h.timestamp <= rupx_cs_mtp(prev)) { err = RUPX_ERR_TIME_TOO_OLD; break; }
        if (h.timestamp > cs->now() + RUPX_FUTURE_TIME_LIMIT) { err = RUPX_ERR_TIME_TOO_NEW; break; }
        if (h.target != rupx_cs_next_target(cs, prev) || rupx_compact_decode(h.target, &targets[i]) != RUPX_OK) {
            err = RUPX_ERR_BAD_TARGET;
            break;
        }
        if ((err = pow_input(cs, prev, &h, auxpows[i], auxpow_lens[i], keys[i], in[i], &in_len[i]))) break;
        if (!(e[i] = new_entry(hd))) { err = RUPX_ERR_IO; break; }
        if (set_auxpow(e[i], auxpows[i], auxpow_lens[i])) { free(e[i]); e[i] = NULL; err = RUPX_ERR_IO; break; }
        link_entry(e[i], prev);
        e[i]->status = RUPX_ENTRY_HEADER | RUPX_ENTRY_PENDING;
        if (insert(cs, e[i])) { free(e[i]); e[i] = NULL; err = RUPX_ERR_IO; break; }
    }
    checked = i;
    /* 2. Proof of work for all of them at once, one run per seed key (keys change every few
     *    thousand blocks, so a batch is usually one run). */
    for (i = 0; i < checked; i = j) {
        if (!e[i]) { j = i + 1; continue; }
        for (j = i + 1; j < checked && (!e[j] || memcmp(keys[j], keys[i], 32) == 0); j++) {
        }
        if ((err2 = pow_run(cs, e, (const uint8_t(*)[32])keys, (const uint8_t(*)[RUPX_MONERO_BLOB_MAX])in, in_len,
                            targets, ok, i, j))) { err = err2; break; }
    }
    /* 3. In order again: keep the good ones; a bad one, and anything built on it, fails. */
    for (i = 0; i < checked; i++) {
        rupx_node_entry *x = e[i];
        if (!x) { /* known before this batch */
            *last = seen[i];
            (*accepted)++;
            continue;
        }
        if (!ok[i] || (PREV(x)->status & RUPX_ENTRY_FAILED)) {
            x->status = RUPX_ENTRY_FAILED;
            if (err != RUPX_ERR_IO) err = RUPX_ERR_BAD_POW; /* forged work outranks a later gap or clock skew */
            continue;
        }
        x->status = RUPX_ENTRY_HEADER;
        if (persist_entry_now(cs, x)) { x->status = RUPX_ENTRY_FAILED; err = RUPX_ERR_IO; continue; }
        if (rupx_chain_better(&x->ce, &cs->best_header->ce)) cs->best_header = x;
        cs->headers_verified++;
        *last = x;
        (*accepted)++;
    }
out:
    free(in);
    free(in_len);
    free(e);
    free(seen);
    free(keys);
    free(targets);
    free(ok);
    return err;
}

/* ---- UTXO view over an LMDB transaction ---- */
typedef struct {
    rupx_chainstate *cs;
    MDB_txn *txn;
} view_ctx;

static int view_get_coin(void *p, const uint8_t txid[32], uint32_t index, rupx_coin *out) {
    view_ctx *v = p;
    return rupx_db_get_coin(&v->cs->db, v->txn, txid, index, out);
}

static uint64_t view_mtp(void *p, uint32_t height) {
    view_ctx *v = p;
    rupx_node_entry *e = rupx_cs_at(v->cs, height);
    return e ? rupx_cs_mtp(e) : 0;
}

int rupx_cs_read_block(rupx_chainstate *cs, const rupx_node_entry *e, uint8_t *buf, size_t cap, size_t *len) {
    if (!(e->status & RUPX_ENTRY_DATA)) return RUPX_ERR_MISSING_INPUT;
    return rupx_blockstore_read(&cs->bs, e->offset, buf, cap, len);
}

int rupx_cs_load_block(rupx_chainstate *cs, const rupx_node_entry *e, rupx_block *b) {
    size_t len;
    int err;
    if ((err = rupx_cs_read_block(cs, e, cs->blockbuf, RUPX_MAX_BLOCK_SIZE, &len))) return err;
    return rupx_block_parse(b, cs->blockbuf, len, cs->txs, POOL_TXS, cs->ins, POOL_IO, cs->outs, POOL_IO);
}

static int undo_append(rupx_chainstate *cs, size_t *used, const uint8_t txid[32], uint32_t index,
                       const rupx_coin *c) {
    uint8_t rec[32 + 4 + 64];
    size_t n;
    memcpy(rec, txid, 32);
    rec[32] = (uint8_t)index; rec[33] = (uint8_t)(index >> 8); rec[34] = (uint8_t)(index >> 16); rec[35] = (uint8_t)(index >> 24);
    n = rupx_coin_serialize(c, rec + 37, sizeof rec - 37);
    rec[36] = (uint8_t)n;
    if (*used + 37 + n > cs->undo_cap) {
        size_t cap = cs->undo_cap * 2 + 37 + n;
        uint8_t *nu = realloc(cs->undo, cap);
        if (!nu) return RUPX_ERR_IO;
        cs->undo = nu;
        cs->undo_cap = cap;
    }
    memcpy(cs->undo + *used, rec, 37 + n);
    *used += 37 + n;
    return RUPX_OK;
}

static int put_outputs(rupx_chainstate *cs, MDB_txn *txn, const rupx_tx *tx, uint32_t height) {
    uint8_t txid[32];
    size_t o;
    rupx_txid(tx, txid);
    for (o = 0; o < tx->n_out; o++) {
        rupx_coin c;
        if (tx->out[o].type == RUPX_NULL_DATA) continue; /* never enters the UTXO set */
        c.amount = tx->out[o].amount;
        c.type = tx->out[o].type;
        memcpy(c.payload, tx->out[o].payload, 32);
        c.payload_len = 32;
        c.height = height;
        c.is_coinbase = tx->is_coinbase;
        if (rupx_db_put_coin(&cs->db, txn, txid, (uint32_t)o, &c)) return RUPX_ERR_IO;
    }
    return RUPX_OK;
}

/* Append txid || tweak for an eligible transaction (SPEC.md §9.2); ineligible ones are skipped. */
static int tweak_append(rupx_chainstate *cs, size_t *used, const rupx_tx *tx, const rupx_coin *coins) {
    uint8_t (*ops)[36], (*keys)[32], ih[32], tweak[33];
    size_t i, nk = 0;
    int err = RUPX_OK;
    ops = malloc(tx->n_in * sizeof *ops);
    keys = malloc(tx->n_in * sizeof *keys);
    if (!ops || !keys) { err = RUPX_ERR_IO; goto done; }
    for (i = 0; i < tx->n_in; i++) {
        memcpy(ops[i], tx->in[i].prev_txid, 32);
        ops[i][32] = (uint8_t)tx->in[i].prev_index; ops[i][33] = (uint8_t)(tx->in[i].prev_index >> 8);
        ops[i][34] = (uint8_t)(tx->in[i].prev_index >> 16); ops[i][35] = (uint8_t)(tx->in[i].prev_index >> 24);
        if (coins[i].type == RUPX_PAY_KEY) memcpy(keys[nk++], coins[i].payload, 32);
    }
    if (nk > 64 || rupx_sp_tweak((const uint8_t(*)[36])ops, tx->n_in, (const uint8_t(*)[32])keys, nk, ih, tweak) != RUPX_OK)
        goto done; /* not eligible (or too many keys for the index): nothing to record */
    if (*used + 65 > cs->tweaks_cap) {
        size_t cap = cs->tweaks_cap * 2 + 65;
        uint8_t *nt = realloc(cs->tweaks, cap);
        if (!nt) { err = RUPX_ERR_IO; goto done; }
        cs->tweaks = nt;
        cs->tweaks_cap = cap;
    }
    rupx_txid(tx, cs->tweaks + *used);
    memcpy(cs->tweaks + *used + 32, tweak, 33);
    *used += 65;
done:
    free(ops);
    free(keys);
    return err;
}

int rupx_cs_get_tweaks(rupx_chainstate *cs, const rupx_node_entry *e, uint8_t **out, size_t *len) {
    MDB_txn *txn;
    const void *v;
    size_t l;
    int err = RUPX_ERR_MISSING_INPUT;
    *out = NULL;
    *len = 0;
    if (rupx_cs_at(cs, e->ce.height) != e) return RUPX_ERR_MISSING_INPUT;
    if (rupx_db_begin(&cs->db, 0, &txn)) return RUPX_ERR_IO;
    if (rupx_db_get(&cs->db, txn, cs->db.tweaks, e->ce.hash, &v, &l)) {
        if ((*out = malloc(l ? l : 1))) {
            memcpy(*out, v, l);
            *len = l;
            err = RUPX_OK;
        } else {
            err = RUPX_ERR_IO;
        }
    }
    rupx_db_abort(txn);
    return err;
}

/* §4.4 steps 4–6 for the block whose parent is the current tip. */
/* ---- every input's spending rule (signature or script), on verify_threads cores ---- */
#define SIG_PARALLEL_MIN 32 /* fewer inputs: not worth starting threads */

typedef struct {
    rupx_chainstate *cs;
    const rupx_block *b;
    size_t n_jobs, stride, first;
    rupx_vm_workspace *ws;
    size_t bad;  /* lowest failing job index seen by this worker, or n_jobs */
    int err;
} sig_worker;

static void *sig_run(void *arg) {
    sig_worker *w = arg;
    size_t j;
    for (j = w->first; j < w->n_jobs && j < w->bad; j += w->stride) { /* higher failures cannot matter */
        const rupx_sig_job *job = &w->cs->sig_jobs[j];
        int err = rupx_tx_check_input(&w->b->txs[job->tx], job->in, w->cs->spent + job->off,
                                      w->cs->sighashes[job->off + job->in], w->ws);
        if (err) {
            w->bad = j;
            w->err = err;
        }
    }
    return NULL;
}

/* The lowest failing input's error, whatever the thread count, so every node reports the same. */
static int check_signatures(rupx_chainstate *cs, const rupx_block *b, size_t n_jobs) {
    pthread_t th[64];
    sig_worker w[64];
    unsigned t, threads = cs->verify_threads ? cs->verify_threads : 1;
    size_t bad = n_jobs;
    int err = RUPX_OK;
    if (threads > 64) threads = 64;
    if (n_jobs < SIG_PARALLEL_MIN) threads = 1;
    while (cs->n_sig_ws < threads) { /* one VM workspace per thread, kept */
        if (!(cs->sig_ws[cs->n_sig_ws] = malloc(sizeof *cs->sig_ws[0]))) break;
        cs->n_sig_ws++;
    }
    if (threads > cs->n_sig_ws) threads = (unsigned)cs->n_sig_ws;
    if (!threads) return RUPX_ERR_IO;
    for (t = 0; t < threads; t++) {
        w[t].cs = cs;
        w[t].b = b;
        w[t].n_jobs = n_jobs;
        w[t].stride = threads;
        w[t].first = t;
        w[t].ws = cs->sig_ws[t];
        w[t].bad = n_jobs;
        w[t].err = RUPX_OK;
    }
    for (t = 1; t < threads; t++)
        if (pthread_create(&th[t], NULL, sig_run, &w[t]) != 0) break;
    if (t < threads) { /* could not start them all: finish the started ones, then do it all here */
        unsigned started = t;
        for (t = 1; t < started; t++) pthread_join(th[t], NULL);
        w[0].stride = 1;
        w[0].bad = n_jobs;
        sig_run(&w[0]);
        return w[0].err;
    }
    sig_run(&w[0]);
    for (t = 1; t < threads; t++) pthread_join(th[t], NULL);
    for (t = 0; t < threads; t++)
        if (w[t].bad < bad) {
            bad = w[t].bad;
            err = w[t].err;
        }
    return err;
}

static int connect_block(rupx_chainstate *cs, rupx_node_entry *e) {
    rupx_block b;
    MDB_txn *txn;
    view_ctx vc;
    rupx_utxo_view view;
    uint64_t fees = 0;
    size_t i, k, undo_used = 0, tweaks_used = 0, off = 0, n_jobs = 0;
    uint32_t height = e->ce.height;
    int err;

    if ((err = rupx_cs_load_block(cs, e, &b))) return err;
    if ((err = rupx_block_check_coinbase_height(&b, height))) return err;
    if ((err = rupx_db_begin(&cs->db, 1, &txn))) return err;
    vc.cs = cs;
    vc.txn = txn;
    view.get_coin = view_get_coin;
    view.mtp = view_mtp;
    view.ctx = &vc;

    if ((err = put_outputs(cs, txn, &b.txs[0], height))) goto fail;
    for (i = 1; i < b.n_tx; i++) {
        const rupx_tx *tx = &b.txs[i];
        uint64_t fee;
        rupx_coin *coins = cs->coins + off;
        if (tx->n_in > RUPX_MAX_TX_IO || off + tx->n_in > POOL_IO) { err = RUPX_ERR_TOO_MANY; goto fail; }
        /* Everything but the spending rules now, in order; those run below on every core. */
        if ((err = rupx_tx_validate_context(tx, &view, height, coins, cs->spent + off, &fee))) goto fail;
        fees += fee;
        if (fees > RUPX_MAX_SUPPLY) { err = RUPX_ERR_AMOUNT_RANGE; goto fail; }
        if ((err = tweak_append(cs, &tweaks_used, tx, coins))) goto fail;
        {
            rupx_sha256_ctx prefix; /* hashed once per transaction (linear), finished per input */
            rupx_sighash_prefix(tx, cs->spent + off, &prefix);
            for (k = 0; k < tx->n_in; k++) rupx_sighash_finish(&prefix, k, cs->sighashes[off + k]);
        }
        for (k = 0; k < tx->n_in; k++) {
            cs->sig_jobs[n_jobs].tx = (uint32_t)i;
            cs->sig_jobs[n_jobs].in = (uint32_t)k;
            cs->sig_jobs[n_jobs++].off = (uint32_t)off;
            if ((err = undo_append(cs, &undo_used, tx->in[k].prev_txid, tx->in[k].prev_index, &coins[k])) ||
                (err = rupx_db_del_coin(&cs->db, txn, tx->in[k].prev_txid, tx->in[k].prev_index)))
                goto fail;
        }
        if ((err = put_outputs(cs, txn, tx, height))) goto fail;
        off += tx->n_in;
    }
    if ((err = rupx_block_check_coinbase_amount(&b, height, fees))) goto fail;
    if ((err = check_signatures(cs, &b, n_jobs))) goto fail;

    if (rupx_db_put(&cs->db, txn, cs->db.undo, e->ce.hash, cs->undo, undo_used) ||
        rupx_db_put(&cs->db, txn, cs->db.tweaks, e->ce.hash, cs->tweaks, tweaks_used) ||
        rupx_db_put(&cs->db, txn, cs->db.meta, TIP_KEY, e->ce.hash, 32)) {
        err = RUPX_ERR_IO;
        goto fail;
    }
    if ((err = rupx_db_commit(txn))) return err;
    if ((err = set_active(cs, height, e))) return err;
    if (cs->on_connect) cs->on_connect(cs->hook_ctx, &b);
    return RUPX_OK;
fail:
    rupx_db_abort(txn);
    return err;
}

static int disconnect_tip(rupx_chainstate *cs) {
    rupx_node_entry *e = rupx_cs_tip(cs);
    rupx_block b;
    MDB_txn *txn;
    const void *undo;
    size_t undo_len, pos, i, o;
    int err;

    if (e->ce.height == 0) return RUPX_ERR_BAD_PREV;
    if ((err = rupx_cs_load_block(cs, e, &b)) || (err = rupx_db_begin(&cs->db, 1, &txn))) return err;
    for (i = b.n_tx; i-- > 0;) {
        uint8_t txid[32];
        rupx_txid(&b.txs[i], txid);
        for (o = 0; o < b.txs[i].n_out; o++)
            if (b.txs[i].out[o].type != RUPX_NULL_DATA) rupx_db_del_coin(&cs->db, txn, txid, (uint32_t)o);
    }
    if (!rupx_db_get(&cs->db, txn, cs->db.undo, e->ce.hash, &undo, &undo_len)) {
        rupx_db_abort(txn);
        return RUPX_ERR_IO;
    }
    for (pos = 0; pos + 37 <= undo_len;) {
        const uint8_t *rec = (const uint8_t *)undo + pos;
        uint32_t index = (uint32_t)rec[32] | (uint32_t)rec[33] << 8 | (uint32_t)rec[34] << 16 | (uint32_t)rec[35] << 24;
        rupx_coin c;
        if (rupx_coin_deserialize(rec + 37, rec[36], &c) || rupx_db_put_coin(&cs->db, txn, rec, index, &c)) {
            rupx_db_abort(txn);
            return RUPX_ERR_IO;
        }
        pos += 37 + rec[36];
    }
    rupx_db_del(&cs->db, txn, cs->db.tweaks, e->ce.hash); /* may be absent on old data dirs */
    if (rupx_db_del(&cs->db, txn, cs->db.undo, e->ce.hash) ||
        rupx_db_put(&cs->db, txn, cs->db.meta, TIP_KEY, PREV(e)->ce.hash, 32)) {
        rupx_db_abort(txn);
        return RUPX_ERR_IO;
    }
    if ((err = rupx_db_commit(txn))) return err;
    cs->tip_height = e->ce.height - 1;
    if (cs->on_disconnect) cs->on_disconnect(cs->hook_ctx, &b);
    return RUPX_OK;
}

static void mark_failed(rupx_chainstate *cs, rupx_node_entry *e) {
    e->status |= RUPX_ENTRY_FAILED;
    persist_entry_now(cs, e);
}

/* Switch to cand if it has more work and every block on its branch has data. */
static int activate(rupx_chainstate *cs, rupx_node_entry *cand) {
    rupx_node_entry *tip = rupx_cs_tip(cs), *x;
    const rupx_chain_entry *fork, **dis = NULL, **con = NULL;
    size_t nd, nc, i, j;
    int err = RUPX_OK;

    if ((cand->status & RUPX_ENTRY_FAILED) || !rupx_chain_better(&cand->ce, &tip->ce)) return RUPX_OK;
    if (!(fork = rupx_chain_fork_point(&tip->ce, &cand->ce))) return RUPX_ERR_BAD_PREV;
    for (x = cand; &x->ce != fork; x = PREV(x))
        if (!(x->status & RUPX_ENTRY_DATA) || (x->status & RUPX_ENTRY_FAILED)) return RUPX_OK; /* wait */
    dis = malloc((tip->ce.height - fork->height + 1) * sizeof *dis);
    con = malloc((cand->ce.height - fork->height + 1) * sizeof *con);
    if (!dis || !con) { err = RUPX_ERR_IO; goto done; }
    if ((err = rupx_chain_reorg_plan(&tip->ce, &cand->ce, dis, tip->ce.height - fork->height + 1, &nd, con,
                                     cand->ce.height - fork->height + 1, &nc)))
        goto done;
    for (i = 0; i < nd; i++)
        if ((err = disconnect_tip(cs))) goto done;
    for (i = 0; i < nc; i++) {
        if ((err = connect_block(cs, (rupx_node_entry *)con[i])) == RUPX_OK) continue;
        /* This block and everything built on it are invalid; restore the old chain. */
        for (j = i; j < nc; j++) mark_failed(cs, (rupx_node_entry *)con[j]);
        for (j = 0; j < i; j++) disconnect_tip(cs);
        for (j = nd; j-- > 0;) connect_block(cs, (rupx_node_entry *)dis[j]);
        goto done;
    }
done:
    free(dis);
    free(con);
    return err;
}

static int accept_block_at(rupx_chainstate *cs, const uint8_t *block, size_t len, int stored, uint64_t offset,
                           rupx_node_entry **out) {
    rupx_block b;
    rupx_node_entry *e;
    int err;
    if ((err = rupx_block_parse(&b, block, len, cs->txs, POOL_TXS, cs->ins, POOL_IO, cs->outs, POOL_IO))) return err;
    if ((err = rupx_cs_accept_header_aux(cs, block, b.auxpow, b.auxpow_len, &e))) return err;
    *out = e;
    if (e->status & RUPX_ENTRY_DATA) return RUPX_OK;
    if (!stored && (err = rupx_blockstore_append(&cs->bs, block, len, &offset))) return err;
    e->offset = offset;
    e->len = (uint32_t)len;
    e->status |= RUPX_ENTRY_DATA;
    if ((err = persist_entry_now(cs, e))) return err;
    if ((err = activate(cs, e))) return err;
    if (cs->best_header != e) activate(cs, cs->best_header); /* blocks that arrived out of order */
    return (e->status & RUPX_ENTRY_FAILED) ? RUPX_ERR_BAD_PREV : RUPX_OK;
}

int rupx_cs_accept_block(rupx_chainstate *cs, const uint8_t *block, size_t len, rupx_node_entry **out) {
    return accept_block_at(cs, block, len, 0, 0, out);
}

int rupx_cs_get_coin(rupx_chainstate *cs, const uint8_t txid[32], uint32_t index, rupx_coin *out) {
    MDB_txn *txn;
    int found;
    if (rupx_db_begin(&cs->db, 0, &txn)) return 0;
    found = rupx_db_get_coin(&cs->db, txn, txid, index, out);
    rupx_db_abort(txn);
    return found;
}

uint64_t rupx_cs_coin_count(rupx_chainstate *cs) {
    MDB_txn *txn;
    uint64_t n;
    if (rupx_db_begin(&cs->db, 0, &txn)) return 0;
    n = rupx_db_coin_count(&cs->db, txn);
    rupx_db_abort(txn);
    return n;
}

/* ---- open: load index, create genesis, recover from the block store ---- */
typedef struct {
    rupx_chainstate *cs;
    int first;
} recover_ctx;

static int recover_cb(void *p, uint64_t offset, const uint8_t *block, size_t len) {
    recover_ctx *rc = p;
    rupx_node_entry *e;
    uint8_t hash[32];
    rupx_reader r;
    rupx_block_header h;
    if (rc->first) { /* the genesis record */
        rc->first = 0;
        return 0;
    }
    rupx_reader_init(&r, block, len);
    if (rupx_header_read(&r, &h)) return 0;
    rupx_block_hash(&h, hash);
    if ((e = rupx_cs_find(rc->cs, hash)) && (e->status & RUPX_ENTRY_DATA)) return 0;
    if (accept_block_at(rc->cs, block, len, 1, offset, &e) == RUPX_OK) rc->cs->recovered_blocks++;
    return 0;
}

typedef struct {
    rupx_node_entry **items;
    size_t n, cap;
} entry_list;

static int load_index(rupx_chainstate *cs, const uint8_t genesis_hash[32]) {
    MDB_txn *txn;
    MDB_cursor *cur;
    MDB_val k, v;
    entry_list all = {NULL, 0, 0};
    const void *tipv;
    size_t tipl, i;
    int rc;
    rupx_node_entry *tip, *x;

    if (rupx_db_begin(&cs->db, 0, &txn) || mdb_cursor_open(txn, cs->db.index, &cur)) return RUPX_ERR_IO;
    for (rc = mdb_cursor_get(cur, &k, &v, MDB_FIRST); rc == 0; rc = mdb_cursor_get(cur, &k, &v, MDB_NEXT)) {
        rupx_node_entry *e;
        rupx_reader r;
        if (v.mv_size < INDEX_VAL_LEN || !(e = new_entry(v.mv_data))) continue;
        rupx_reader_init(&r, (const uint8_t *)v.mv_data + RUPX_HEADER_LEN, v.mv_size - RUPX_HEADER_LEN);
        rupx_read_u8(&r, &e->status);
        rupx_read_u64(&r, &e->offset);
        rupx_read_u32(&r, &e->len);
        if (rupx_reader_remaining(&r)) { /* a merge-mined header's proof */
            const uint8_t *aux;
            size_t alen;
            if (rupx_read_bytes(&r, RUPX_AUXPOW_MAX, &aux, &alen) || set_auxpow(e, aux, alen)) e->status |= RUPX_ENTRY_FAILED;
        }
        if (all.n == all.cap) {
            size_t ncap = all.cap ? all.cap * 2 : 1024;
            rupx_node_entry **ni = realloc(all.items, ncap * sizeof *ni);
            if (!ni) break;
            all.items = ni;
            all.cap = ncap;
        }
        all.items[all.n++] = e;
        insert(cs, e);
    }
    mdb_cursor_close(cur);
    if (!rupx_db_get(&cs->db, txn, cs->db.meta, TIP_KEY, &tipv, &tipl) ||
        tipl != 32) {
        rupx_db_abort(txn);
        free(all.items);
        return RUPX_ERR_IO;
    }
    tip = rupx_cs_find(cs, tipv);
    rupx_db_abort(txn);

    /* Link parents before children: resolve each entry by walking up to a linked ancestor. */
    for (i = 0; i < all.n; i++) {
        rupx_node_entry *stack_top = all.items[i];
        entry_list path = {NULL, 0, 0};
        while (stack_top && stack_top->ce.chain_work.w[0] == 0 && !stack_top->ce.prev &&
               memcmp(stack_top->ce.hash, genesis_hash, 32) != 0) {
            rupx_reader r;
            rupx_block_header h;
            if (path.n == path.cap) {
                size_t ncap = path.cap ? path.cap * 2 : 64;
                rupx_node_entry **np = realloc(path.items, ncap * sizeof *np);
                if (!np) break;
                path.items = np;
                path.cap = ncap;
            }
            path.items[path.n++] = stack_top;
            rupx_reader_init(&r, stack_top->header, RUPX_HEADER_LEN);
            rupx_header_read(&r, &h);
            stack_top = rupx_cs_find(cs, h.prev_hash);
        }
        if (!stack_top) { /* parent missing from the index: cannot be placed in the tree */
            while (path.n) path.items[--path.n]->status |= RUPX_ENTRY_FAILED;
            free(path.items);
            continue;
        }
        if (memcmp(stack_top->ce.hash, genesis_hash, 32) == 0 && rupx_u256_is_zero(&stack_top->ce.chain_work))
            link_entry(stack_top, NULL);
        while (path.n) {
            rupx_node_entry *e = path.items[--path.n];
            rupx_reader r;
            rupx_block_header h;
            rupx_reader_init(&r, e->header, RUPX_HEADER_LEN);
            rupx_header_read(&r, &h);
            link_entry(e, rupx_cs_find(cs, h.prev_hash));
        }
        free(path.items);
    }
    for (i = 0; i < all.n; i++)
        if (rupx_chain_better(&all.items[i]->ce, &cs->best_header->ce) && !(all.items[i]->status & RUPX_ENTRY_FAILED))
            cs->best_header = all.items[i];
    free(all.items);
    if (!tip) return RUPX_ERR_IO;
    for (x = tip; x; x = PREV(x))
        if (set_active(cs, x->ce.height, x)) return RUPX_ERR_IO;
    cs->tip_height = tip->ce.height;
    return RUPX_OK;
}

int rupx_cs_open(rupx_chainstate *cs, rupx_net net, const char *datadir) {
    char path[1024];
    uint8_t gen[512], ghash[32];
    size_t glen;
    rupx_reader r;
    rupx_block_header gh;
    rupx_node_entry *g;
    recover_ctx rc;
    int err, fresh;

    memset(cs, 0, sizeof *cs);
    cs->net = net;
    cs->pow_limit = rupx_net_pow_limit(net);
    cs->verify_threads = 1; /* the node raises this to its core count (-par) */
    cs->now = wall_clock;
    if ((err = rupx_genesis_build(net, gen, sizeof gen, &glen))) return err;
    rupx_reader_init(&r, gen, glen);
    rupx_header_read(&r, &gh);
    rupx_block_hash(&gh, ghash);

    cs->nbuckets = 1024;
    cs->buckets = calloc(cs->nbuckets, sizeof *cs->buckets);
    cs->blockbuf = malloc(RUPX_MAX_BLOCK_SIZE);
    cs->txs = malloc(POOL_TXS * sizeof *cs->txs);
    cs->ins = malloc(POOL_IO * sizeof *cs->ins);
    cs->outs = malloc(POOL_IO * sizeof *cs->outs);
    /* Block-wide: every input of a block keeps its spent output until the signatures are checked. */
    cs->coins = malloc(POOL_IO * sizeof *cs->coins);
    cs->spent = malloc(POOL_IO * sizeof *cs->spent);
    cs->sig_jobs = malloc(POOL_IO * sizeof *cs->sig_jobs);
    cs->sighashes = malloc(POOL_IO * sizeof *cs->sighashes);
    cs->ws = malloc(sizeof *cs->ws);
    cs->undo_cap = 65536;
    cs->undo = malloc(cs->undo_cap);
    cs->tweaks_cap = 65 * 64;
    cs->tweaks = malloc(cs->tweaks_cap);
    if (!cs->buckets || !cs->blockbuf || !cs->txs || !cs->ins || !cs->outs || !cs->coins || !cs->spent || !cs->sig_jobs || !cs->sighashes || !cs->ws ||
        !cs->undo || !cs->tweaks)
        return RUPX_ERR_IO;

    mkdir(datadir, 0700);
    snprintf(path, sizeof path, "%s/blocks.dat", datadir);
    if ((err = rupx_blockstore_open(&cs->bs, path))) return err;
    snprintf(path, sizeof path, "%s/chainstate", datadir);
    if ((err = rupx_db_open(&cs->db, path))) return err;

    {
        MDB_txn *txn;
        const void *v;
        size_t l;
        rupx_db_begin(&cs->db, 0, &txn);
        fresh = !rupx_db_get(&cs->db, txn, cs->db.meta, TIP_KEY, &v, &l);
        rupx_db_abort(txn);
    }

    if (!(g = new_entry(gen))) return RUPX_ERR_IO;
    if (fresh) {
        MDB_txn *txn;
        uint8_t first[512];
        size_t flen;
        link_entry(g, NULL);
        /* Reuse a genesis already in the store (chain state deleted for a rebuild). */
        if (cs->bs.size > 0 && rupx_blockstore_read(&cs->bs, 0, first, sizeof first, &flen) == RUPX_OK) {
            if (flen != glen || memcmp(first, gen, glen) != 0) return RUPX_ERR_BAD_CONFIG; /* other network */
            g->offset = 0;
        } else if ((err = rupx_blockstore_append(&cs->bs, gen, glen, &g->offset))) {
            return err;
        }
        g->len = (uint32_t)glen;
        g->status = RUPX_ENTRY_HEADER | RUPX_ENTRY_DATA;
        if (insert(cs, g) || rupx_db_begin(&cs->db, 1, &txn)) return RUPX_ERR_IO;
        if (persist_entry(cs, txn, g) ||
            rupx_db_put(&cs->db, txn, cs->db.meta, TIP_KEY, g->ce.hash, 32) ||
            rupx_db_commit(txn))
            return RUPX_ERR_IO;
        cs->best_header = g;
        if ((err = set_active(cs, 0, g))) return err;
    } else {
        free(g);
        cs->best_header = NULL;
        {
            /* best_header must be non-NULL while loading; start from a zero-work sentinel. */
            static rupx_node_entry sentinel;
            cs->best_header = &sentinel;
            if ((err = load_index(cs, ghash))) return err;
            if (cs->best_header == &sentinel) cs->best_header = rupx_cs_tip(cs);
        }
        if (memcmp(cs->active[0]->ce.hash, ghash, 32) != 0) return RUPX_ERR_BAD_CONFIG;
    }

    /* Blocks stored but not yet indexed (crash between the two writes) are re-validated. */
    rc.cs = cs;
    rc.first = 1;
    return rupx_blockstore_scan(&cs->bs, recover_cb, &rc);
}

void rupx_cs_close(rupx_chainstate *cs) {
    size_t i;
    if (cs->hdr_miner) rupx_pow_miner_free(cs->hdr_miner);
    cs->hdr_miner = NULL;
    for (i = 0; cs->buckets && i < cs->nbuckets; i++)
        while (cs->buckets[i]) {
            rupx_node_entry *e = cs->buckets[i];
            cs->buckets[i] = e->hnext;
            free(e->auxpow);
            free(e);
        }
    free(cs->buckets);
    free(cs->active);
    free(cs->blockbuf);
    free(cs->txs);
    free(cs->ins);
    free(cs->outs);
    free(cs->coins);
    free(cs->spent);
    free(cs->sig_jobs);
    free(cs->sighashes);
    for (i = 0; i < cs->n_sig_ws; i++) free(cs->sig_ws[i]);
    free(cs->ws);
    free(cs->undo);
    free(cs->tweaks);
    rupx_db_close(&cs->db);
    rupx_blockstore_close(&cs->bs);
    memset(cs, 0, sizeof *cs);
}
