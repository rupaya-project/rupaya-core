/* SPEC.md §2.1–§2.3, §2.6: transaction parsing, identifiers and signature hash.
 * Zero-copy: parsed fields point into the caller's buffer, which must outlive the rupx_tx. */
#ifndef RUPX_TX_H
#define RUPX_TX_H

#include <stddef.h>
#include <stdint.h>

#include "rupx/encoding.h"
#include "rupx/hash.h"

#define RUPX_MAX_SUPPLY 10000000000000000ULL /* 10^16 paisa = 100,000,000 RUPX */
#define RUPX_MAX_TX_IO 2500
#define RUPX_MAX_TX_SIZE 1000000
#define RUPX_MAX_WITNESS_ITEMS 100
#define RUPX_MAX_WITNESS_ITEM 10000
#define RUPX_MAX_NULL_DATA 80
#define RUPX_MAX_COINBASE_EXTRA 100

enum { RUPX_PAY_KEY = 0x00, RUPX_PAY_SCRIPT = 0x01, RUPX_NULL_DATA = 0x02, RUPX_PAY_PQ = 0x03 };

typedef struct {
    const uint8_t *prev_txid; /* 32 bytes */
    uint32_t prev_index;
    uint32_t sequence;
    const uint8_t *witness;   /* this input's witness, starting at its n_items varint */
    size_t witness_len;
    uint32_t n_items;
} rupx_txin;

typedef struct {
    uint64_t amount;
    uint8_t type;
    const uint8_t *payload;
    size_t payload_len;       /* 32 for PAY_KEY / PAY_SCRIPT / PAY_PQ, 0..80 for NULL_DATA */
} rupx_txout;

typedef struct {
    uint64_t version;
    uint64_t locktime;
    rupx_txin *in;
    size_t n_in;
    rupx_txout *out;
    size_t n_out;
    const uint8_t *raw;       /* full serialization */
    size_t base_len;          /* bytes of raw before the witnesses */
    size_t len;               /* bytes of raw in total */
    int is_coinbase;
} rupx_tx;

/* Parse exactly buf[0..len) per §2.1–§2.2 into caller arrays (capacity in_cap / out_cap).
 * Returns RUPX_OK, a §2 error, or RUPX_ERR_CAPACITY if the arrays are too small. */
int rupx_tx_parse(rupx_tx *tx, const uint8_t *buf, size_t len, rupx_txin *in, size_t in_cap,
                  rupx_txout *out, size_t out_cap);

/* Read one output (amount, type, payload) per §2.1 rules. */
int rupx_read_txout(rupx_reader *r, rupx_txout *out);
int rupx_write_txout(rupx_writer *w, const rupx_txout *out);

/* §2.3 */
void rupx_txid(const rupx_tx *tx, uint8_t out[32]);
void rupx_wtxid(const rupx_tx *tx, uint8_t out[32]);

/* Witness item k (0-based) of input i. */
int rupx_tx_witness_item(const rupx_tx *tx, size_t i, uint32_t k, const uint8_t **item,
                         size_t *item_len);

/* §2.6: spent[] has tx->n_in entries, the outputs being spent, in input order. */
void rupx_sighash(const rupx_tx *tx, const rupx_txout *spent, size_t index, uint8_t out[32]);
/* The same digest in two steps: the part shared by every input once, then each input's index. */
void rupx_sighash_prefix(const rupx_tx *tx, const rupx_txout *spent, rupx_sha256_ctx *h);
void rupx_sighash_finish(const rupx_sha256_ctx *prefix, size_t index, uint8_t out[32]);

/* H_"RUPX/script"(script), the PAY_SCRIPT payload. */
void rupx_script_hash(const uint8_t *script, size_t len, uint8_t out[32]);

#endif
