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

#define RUPX_BLOCK_AUXPOW_MAX 4000 /* §4.3 / §5.5 */

typedef struct {
    rupx_block_header header;
    const uint8_t *auxpow;      /* §5.5 proof when pow_type is 1, else NULL */
    size_t auxpow_len;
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

/* §4.2 inclusion proof (RFC 9162 audit path with RUPX tags) for leaf `index` of n: sibling
 * hashes from the leaf upwards. Returns the count, or 0 with *err set (index out of range, or
 * more than cap hashes). A block's 16k transactions need 14; 32 covers any tree. */
#define RUPX_MERKLE_MAX_PATH 32
size_t rupx_merkle_path(rupx_leaf_fn get_leaf, void *ctx, size_t n, size_t index, uint8_t (*path)[32], size_t cap,
                        int *err);
/* 1 if `path` proves `leaf` is leaf `index` of an n-leaf tree whose root is `root`. */
int rupx_merkle_verify(const uint8_t leaf[32], size_t index, size_t n, const uint8_t (*path)[32], size_t len,
                       const uint8_t root[32]);

/* §4.1–§4.3: parse and run context-free checks. Transactions go into txs[0 … tx_cap), their
 * inputs and outputs into the shared pools. RUPX_ERR_CAPACITY if any array is too small. */
int rupx_block_parse(rupx_block *b, const uint8_t *buf, size_t len, rupx_tx *txs, size_t tx_cap,
                     rupx_txin *in_pool, size_t in_cap, rupx_txout *out_pool, size_t out_cap);

/* §4.4 step 4: the coinbase's prev_index is the block height (RUPX_ERR_BAD_COINBASE). */
int rupx_block_check_coinbase_height(const rupx_block *b, uint32_t height);
/* §4.4 step 6: Σ coinbase outputs ≤ subsidy(height) + fees (RUPX_ERR_BAD_COINBASE_AMOUNT). */
int rupx_block_check_coinbase_amount(const rupx_block *b, uint32_t height, uint64_t fees);

/* Assemble a block: a coinbase at `height` with cb_outs followed by the witness commitment
 * (§4.3 step 5), then txs[0 … n); Merkle root computed; header from the given fields. */
typedef struct {
    uint32_t version;
    const uint8_t *prev_hash; /* 32 bytes */
    uint64_t timestamp;
    uint32_t target;
    uint64_t nonce;
} rupx_header_fields;

int rupx_block_assemble(const rupx_header_fields *hf, uint32_t height, const rupx_txout *cb_outs, size_t n_cb_outs,
                        const uint8_t *const *txs, const size_t *tx_lens, size_t n, uint8_t *out, size_t cap,
                        size_t *len);

#endif
