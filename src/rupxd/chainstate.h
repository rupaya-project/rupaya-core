/* Chain state: in-memory block index + LMDB UTXO set + block store, and the contextual rules of
 * SPEC.md §4.4 (time, target, proof of work, coinbase, transactions in order, coinbase amount). */
#ifndef RUPXD_CHAINSTATE_H
#define RUPXD_CHAINSTATE_H

#include <stddef.h>
#include <stdint.h>

#include "blockstore.h"
#include "rupx/block.h"
#include "rupx/chain.h"
#include "rupx/envelope.h"
#include "rupx/tx_validate.h"
#include "utxodb.h"

#define RUPX_HEADER_LEN (RUPX_HEADER_CORE_LEN + 1)

enum { RUPX_ENTRY_HEADER = 1, RUPX_ENTRY_DATA = 2, RUPX_ENTRY_FAILED = 4 };

typedef struct rupx_node_entry {
    rupx_chain_entry ce; /* first: ce.prev points at the parent's ce */
    struct rupx_node_entry *skip;  /* ancestor for O(log n) lookups (Bitcoin-style skip list) */
    struct rupx_node_entry *hnext; /* hash-table chain */
    uint64_t timestamp;
    uint8_t header[RUPX_HEADER_LEN];
    uint8_t status;
    uint64_t offset;
    uint32_t len;
    uint64_t requested_at;         /* sync: when we last asked a peer for this block (not persisted) */
    uint8_t *auxpow;               /* §5.5 proof when pow_type is 1 (its last 32 bytes are the seed) */
    uint16_t auxpow_len;
    uint32_t seed_first;           /* §5.5 step 6: height of this seed's first use; UINT32_MAX = not yet known */
} rupx_node_entry;

typedef struct {
    uint32_t tx, in, off; /* transaction index in the block, input index, its spent outputs' offset */
} rupx_sig_job;

typedef struct rupx_chainstate {
    rupx_net net;
    uint32_t pow_limit;
    rupx_db db;
    rupx_blockstore bs;
    rupx_node_entry **buckets;
    size_t nbuckets, count;
    rupx_node_entry **active;
    size_t active_cap;
    uint32_t tip_height;
    rupx_node_entry *best_header;
    /* scratch for parsing and validating one block at a time */
    uint8_t *blockbuf;
    rupx_tx *txs;
    rupx_txin *ins;
    rupx_txout *outs;
    rupx_coin *coins;
    rupx_txout *spent;
    rupx_vm_workspace *ws;
    rupx_sig_job *sig_jobs;         /* one per input of the block being connected */
    uint8_t (*sighashes)[32];       /* each input's sighash, computed linearly before the checks */
    rupx_vm_workspace *sig_ws[64];  /* one per signature-checking thread */
    size_t n_sig_ws;
    uint8_t *undo;
    size_t undo_cap;
    uint8_t *tweaks;               /* scratch for one block's tweak records */
    size_t tweaks_cap;
    uint64_t (*now)(void);          /* wall clock; replaceable in tests */
    void (*on_connect)(void *ctx, const rupx_block *b);
    void (*on_disconnect)(void *ctx, const rupx_block *b);
    void *hook_ctx;
    uint64_t recovered_blocks;      /* blocks re-validated from the store at open */
    unsigned verify_threads;        /* header proof-of-work threads (rupx_cs_accept_headers) */
    struct rupx_pow_miner *hdr_miner; /* kept across batches for one seed key */
    uint8_t hdr_miner_key[32];
    uint64_t headers_verified;      /* progress, for display */
} rupx_chainstate;

int rupx_cs_open(rupx_chainstate *cs, rupx_net net, const char *datadir);
void rupx_cs_close(rupx_chainstate *cs);

rupx_node_entry *rupx_cs_find(const rupx_chainstate *cs, const uint8_t hash[32]);
rupx_node_entry *rupx_cs_tip(const rupx_chainstate *cs);
rupx_node_entry *rupx_cs_at(const rupx_chainstate *cs, uint32_t height); /* active chain */
rupx_node_entry *rupx_cs_ancestor(rupx_node_entry *e, uint32_t height);

/* §4.4 steps 1–3 for a header (89 bytes). *out is the (new or existing) entry. */
int rupx_cs_accept_header(rupx_chainstate *cs, const uint8_t header[RUPX_HEADER_LEN], rupx_node_entry **out);
/* The same, for a header with its §5.5 proof (auxpow NULL when pow_type is 0). */
int rupx_cs_accept_header_aux(rupx_chainstate *cs, const uint8_t header[RUPX_HEADER_LEN], const uint8_t *auxpow,
                              size_t auxpow_len, rupx_node_entry **out);
/* §6.4 HEADERS entry: the header, then `bytes auxpow` if pow_type is 1. */
size_t rupx_cs_wire_header(const rupx_node_entry *e, uint8_t *out, size_t cap); /* 0 if cap is too small */
int rupx_cs_read_wire_header(rupx_reader *r, const uint8_t **header, const uint8_t **auxpow, size_t *auxpow_len);
/* n consecutive headers: the same checks, with proof of work hashed on verify_threads cores (each
 * accepted header is saved at once, so an interrupted sync resumes). *accepted counts those kept;
 * *last is the last header kept. The first error found is returned (as accept_header would). */
int rupx_cs_accept_headers(rupx_chainstate *cs, const uint8_t *const *headers, const uint8_t *const *auxpows,
                           const size_t *auxpow_lens, size_t n, size_t *accepted, rupx_node_entry **last);
/* §4.3 + §4.4: validate, store, and make it the tip if it has the most work. */
int rupx_cs_accept_block(rupx_chainstate *cs, const uint8_t *block, size_t len, rupx_node_entry **out);

/* Values a miner needs for the block after prev. */
uint32_t rupx_cs_next_target(const rupx_chainstate *cs, rupx_node_entry *prev);
uint64_t rupx_cs_mtp(rupx_node_entry *e);
void rupx_cs_seed_key(rupx_node_entry *prev, uint32_t height, uint8_t key[32]);

/* Read and parse a stored block into the chain state's scratch (valid until the next block call). */
int rupx_cs_load_block(rupx_chainstate *cs, const rupx_node_entry *e, rupx_block *b);
int rupx_cs_read_block(rupx_chainstate *cs, const rupx_node_entry *e, uint8_t *buf, size_t cap, size_t *len);
/* UTXO lookup outside block connection (fresh read transaction). */
int rupx_cs_get_coin(rupx_chainstate *cs, const uint8_t txid[32], uint32_t index, rupx_coin *out);
uint64_t rupx_cs_coin_count(rupx_chainstate *cs);
/* Silent-payment tweaks of a connected block: records of txid[32] || tweak[33] (SPEC.md §9.4).
 * Returns RUPX_OK and a malloc'd buffer (free it), or an error if the block is not connected. */
int rupx_cs_get_tweaks(rupx_chainstate *cs, const rupx_node_entry *e, uint8_t **out, size_t *len);

#endif
