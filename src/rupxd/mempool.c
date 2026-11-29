#include "mempool.h"

#include <stdlib.h>
#include <string.h>

#include "rupx/error.h"

/* shortcut: linear scans over the pool; replace with txid/outpoint hash maps when pools exceed
 * ~10,000 transactions (early network traffic is far below that). */

void rupx_mempool_init(rupx_mempool *mp, rupx_chainstate *cs) {
    memset(mp, 0, sizeof *mp);
    mp->cs = cs;
    mp->max_bytes = RUPX_MEMPOOL_MAX_BYTES;
}

static void free_entry(rupx_mp_entry *e) {
    free(e->raw);
    free(e);
}

void rupx_mempool_free(rupx_mempool *mp) {
    while (mp->head) {
        rupx_mp_entry *e = mp->head;
        mp->head = e->next;
        free_entry(e);
    }
    mp->count = mp->bytes = 0;
}

rupx_mp_entry *rupx_mempool_find(const rupx_mempool *mp, const uint8_t txid[32]) {
    rupx_mp_entry *e;
    for (e = mp->head; e; e = e->next)
        if (memcmp(e->txid, txid, 32) == 0) return e;
    return NULL;
}

/* Parse a pooled transaction into the given arrays (pool entries are always valid). */
static void parse_entry(const rupx_mp_entry *e, rupx_tx *tx, rupx_txin *in, rupx_txout *out) {
    rupx_tx_parse(tx, e->raw, e->len, in, RUPX_MAX_TX_IO, out, RUPX_MAX_TX_IO);
}

/* 1 if some pooled transaction spends (txid, index). */
static int pool_spends(const rupx_mempool *mp, const uint8_t txid[32], uint32_t index) {
    static rupx_txin in[RUPX_MAX_TX_IO];
    static rupx_txout out[RUPX_MAX_TX_IO];
    rupx_mp_entry *e;
    rupx_tx tx;
    size_t i;
    for (e = mp->head; e; e = e->next) {
        parse_entry(e, &tx, in, out);
        for (i = 0; i < tx.n_in; i++)
            if (tx.in[i].prev_index == index && memcmp(tx.in[i].prev_txid, txid, 32) == 0) return 1;
    }
    return 0;
}

typedef struct {
    rupx_mempool *mp;
    int conflict;
} view_ctx;

/* UTXO view = chain UTXO set + outputs of pooled transactions − outputs the pool already spends. */
static int view_get_coin(void *p, const uint8_t txid[32], uint32_t index, rupx_coin *out) {
    view_ctx *v = p;
    rupx_mp_entry *parent;
    if (pool_spends(v->mp, txid, index)) {
        v->conflict = 1;
        return 0;
    }
    if ((parent = rupx_mempool_find(v->mp, txid))) {
        static rupx_txin in[RUPX_MAX_TX_IO];
        static rupx_txout outs[RUPX_MAX_TX_IO];
        rupx_tx tx;
        parse_entry(parent, &tx, in, outs);
        if (index >= tx.n_out || tx.out[index].type == RUPX_NULL_DATA) return 0;
        out->amount = tx.out[index].amount;
        out->type = tx.out[index].type;
        memcpy(out->payload, tx.out[index].payload, 32);
        out->payload_len = 32;
        out->height = rupx_cs_tip(v->mp->cs)->ce.height + 1; /* unconfirmed */
        out->is_coinbase = 0;
        return 1;
    }
    return rupx_cs_get_coin(v->mp->cs, txid, index, out);
}

int rupx_mempool_get_coin(rupx_mempool *mp, const uint8_t txid[32], uint32_t index, rupx_coin *out) {
    view_ctx v;
    v.mp = mp;
    v.conflict = 0;
    /* Unlike validation, already-spent-in-pool coins are still reported (they exist). */
    if (rupx_mempool_find(mp, txid) || rupx_cs_get_coin(mp->cs, txid, index, out)) {
        if (rupx_cs_get_coin(mp->cs, txid, index, out)) return 1;
        {
            static rupx_txin in[RUPX_MAX_TX_IO];
            static rupx_txout outs[RUPX_MAX_TX_IO];
            rupx_tx tx;
            parse_entry(rupx_mempool_find(mp, txid), &tx, in, outs);
            if (index >= tx.n_out || tx.out[index].type == RUPX_NULL_DATA) return 0;
            out->amount = tx.out[index].amount;
            out->type = tx.out[index].type;
            memcpy(out->payload, tx.out[index].payload, 32);
            out->payload_len = 32;
            out->height = rupx_cs_tip(mp->cs)->ce.height + 1;
            out->is_coinbase = 0;
            return 1;
        }
    }
    (void)v;
    return 0;
}

static uint64_t view_mtp(void *p, uint32_t height) {
    view_ctx *v = p;
    rupx_node_entry *e = rupx_cs_at(v->mp->cs, height);
    return e ? rupx_cs_mtp(e) : 0;
}

static void unlink_entry(rupx_mempool *mp, rupx_mp_entry *target) {
    rupx_mp_entry **pp;
    for (pp = &mp->head; *pp; pp = &(*pp)->next)
        if (*pp == target) {
            *pp = target->next;
            mp->count--;
            mp->bytes -= target->len;
            free_entry(target);
            return;
        }
}

/* First pooled transaction spending any output of txid, or NULL. The scan finishes before the
 * caller frees anything, so no freed entry is ever dereferenced. */
static rupx_mp_entry *find_child(rupx_mempool *mp, const uint8_t txid[32]) {
    static rupx_txin in[RUPX_MAX_TX_IO];
    static rupx_txout out[RUPX_MAX_TX_IO];
    rupx_mp_entry *x;
    rupx_tx tx;
    size_t i;
    for (x = mp->head; x; x = x->next) {
        parse_entry(x, &tx, in, out);
        for (i = 0; i < tx.n_in; i++)
            if (memcmp(tx.in[i].prev_txid, txid, 32) == 0) return x;
    }
    return NULL;
}

/* First pooled transaction spending exactly (txid, index), or NULL. */
static rupx_mp_entry *find_spender(rupx_mempool *mp, const uint8_t txid[32], uint32_t index) {
    static rupx_txin in[RUPX_MAX_TX_IO];
    static rupx_txout out[RUPX_MAX_TX_IO];
    rupx_mp_entry *x;
    rupx_tx tx;
    size_t i;
    for (x = mp->head; x; x = x->next) {
        parse_entry(x, &tx, in, out);
        for (i = 0; i < tx.n_in; i++)
            if (tx.in[i].prev_index == index && memcmp(tx.in[i].prev_txid, txid, 32) == 0) return x;
    }
    return NULL;
}

/* Remove e and, recursively, every pooled transaction that spends its outputs. */
static void remove_with_descendants(rupx_mempool *mp, rupx_mp_entry *e) {
    uint8_t txid[32];
    rupx_mp_entry *child;
    memcpy(txid, e->txid, 32);
    unlink_entry(mp, e);
    while ((child = find_child(mp, txid))) remove_with_descendants(mp, child);
}

static void evict_to_fit(rupx_mempool *mp) {
    while (mp->bytes > mp->max_bytes && mp->head) {
        rupx_mp_entry *e, *worst = mp->head;
        for (e = mp->head; e; e = e->next) /* lowest fee rate: fee/len, compared without division */
            if (e->fee * worst->len < worst->fee * e->len) worst = e;
        remove_with_descendants(mp, worst);
    }
}

int rupx_mempool_accept(rupx_mempool *mp, const uint8_t *raw, size_t len, uint8_t txid_out[32]) {
    static rupx_txin in[RUPX_MAX_TX_IO];
    static rupx_txout out[RUPX_MAX_TX_IO], spent[RUPX_MAX_TX_IO];
    static rupx_coin coins[RUPX_MAX_TX_IO];
    static rupx_vm_workspace ws;
    rupx_tx tx;
    rupx_utxo_view view;
    view_ctx vc;
    rupx_mp_entry *e;
    uint64_t fee;
    int err;

    if ((err = rupx_tx_parse(&tx, raw, len, in, RUPX_MAX_TX_IO, out, RUPX_MAX_TX_IO))) return err;
    if (tx.is_coinbase) return RUPX_ERR_COINBASE_FORM;
    rupx_txid(&tx, txid_out);
    if (rupx_mempool_find(mp, txid_out)) return RUPX_ERR_ALREADY_KNOWN;
    vc.mp = mp;
    vc.conflict = 0;
    view.get_coin = view_get_coin;
    view.mtp = view_mtp;
    view.ctx = &vc;
    err = rupx_tx_validate(&tx, &view, rupx_cs_tip(mp->cs)->ce.height + 1, coins, spent, &ws, &fee);
    if (err == RUPX_ERR_MISSING_INPUT && vc.conflict) return RUPX_ERR_MEMPOOL_CONFLICT;
    if (err) return err;
    if (fee < (uint64_t)RUPX_MIN_RELAY_FEERATE * len) return RUPX_ERR_FEE_TOO_LOW;

    if (!(e = calloc(1, sizeof *e)) || !(e->raw = malloc(len))) {
        free(e);
        return RUPX_ERR_IO;
    }
    memcpy(e->txid, txid_out, 32);
    memcpy(e->raw, raw, len);
    e->len = len;
    e->fee = fee;
    e->seq = mp->next_seq++;
    {
        rupx_mp_entry **pp = &mp->head;
        while (*pp) pp = &(*pp)->next;
        *pp = e;
    }
    mp->count++;
    mp->bytes += len;
    evict_to_fit(mp);
    return rupx_mempool_find(mp, txid_out) ? RUPX_OK : RUPX_ERR_MEMPOOL_FULL;
}

void rupx_mempool_block_connected(rupx_mempool *mp, const rupx_block *b) {
    size_t i, k;
    for (i = 1; i < b->n_tx; i++) {
        uint8_t txid[32];
        rupx_mp_entry *e;
        rupx_txid(&b->txs[i], txid);
        if ((e = rupx_mempool_find(mp, txid))) unlink_entry(mp, e); /* included: children stay valid */
        /* Anything else spending the same coins now conflicts with the chain. */
        for (k = 0; k < b->txs[i].n_in; k++) {
            rupx_mp_entry *x;
            while ((x = find_spender(mp, b->txs[i].in[k].prev_txid, b->txs[i].in[k].prev_index)))
                remove_with_descendants(mp, x);
        }
    }
}

void rupx_mempool_block_disconnected(rupx_mempool *mp, const rupx_block *b) {
    /* shortcut: re-validates the whole pool on every disconnected block (O(pool) per block);
     * fine while pools are small, upgrade with indexed descendants when they are not. */
    rupx_mp_entry *old = mp->head, *e;
    uint8_t **raws;
    size_t *lens, n = 0, i, cap = b->n_tx + mp->count;
    uint8_t txid[32];
    if (!(raws = malloc(cap * sizeof *raws)) || !(lens = malloc(cap * sizeof *lens))) {
        free(raws);
        return;
    }
    for (i = 1; i < b->n_tx; i++) { /* block order keeps in-block parents first */
        if (!(raws[n] = malloc(b->txs[i].len))) continue;
        memcpy(raws[n], b->txs[i].raw, b->txs[i].len);
        lens[n++] = b->txs[i].len;
    }
    for (e = old; e; e = e->next) { /* then the existing pool, in its order */
        raws[n] = e->raw;
        lens[n++] = e->len;
        e->raw = NULL;
    }
    while (old) {
        e = old;
        old = e->next;
        free(e);
    }
    mp->head = NULL;
    mp->count = mp->bytes = 0;
    for (i = 0; i < n; i++) {
        rupx_mempool_accept(mp, raws[i], lens[i], txid); /* invalid now: simply not re-added */
        free(raws[i]);
    }
    free(raws);
    free(lens);
}
