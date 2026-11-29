/* SPEC.md §4: block header, Merkle tree, block parsing with context-free checks. Zero-copy. */
#ifndef RUPX_BLOCK_H
#define RUPX_BLOCK_H

#include <stddef.h>
#include <stdint.h>

#include "rupx/tx.h"

#define RUPX_HEADER_CORE_LEN 88
#define RUPX_MAX_BLOCK_SIZE 1000000

typedef struct {
    uint32_t version;
    const uint8_t *prev_hash;   /* 32 */
    const uint8_t *merkle_root; /* 32 */
    uint64_t timestamp;
    uint32_t target;            /* compact */
    uint64_t nonce;
    uint8_t pow_type;
    const uint8_t *core;        /* the 88-byte header core */
} rupx_block_header;

typedef struct {
    rupx_block_header header;
    rupx_tx *txs;
    size_t n_tx;
    const uint8_t *raw;
    size_t len;
} rupx_block;

/* Parse the header (core + pow_type) at r; does not check pow_type beyond 0/1. */
int rupx_header_read(rupx_reader *r, rupx_block_header *h);
void rupx_block_hash(const rupx_block_header *h, uint8_t out[32]);

/* §4.2 Merkle tree hash over n ≥ 1 leaves supplied by get_leaf. No heap; recursion depth log2 n. */
typedef void (*rupx_leaf_fn)(void *ctx, size_t i, uint8_t out[32]);
void rupx_merkle_root(rupx_leaf_fn get_leaf, void *ctx, size_t n, uint8_t out[32]);

/* §4.1–§4.3: parse and run context-free checks. Transactions go into txs[0 … tx_cap), their
 * inputs and outputs into the shared pools. RUPX_ERR_CAPACITY if any array is too small. */
int rupx_block_parse(rupx_block *b, const uint8_t *buf, size_t len, rupx_tx *txs, size_t tx_cap,
                     rupx_txin *in_pool, size_t in_cap, rupx_txout *out_pool, size_t out_cap);

#endif
