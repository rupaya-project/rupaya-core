/* Caller-supplied chain state for contextual validation. rupx-core never does I/O: the node
 * (or a test, or a hardware wallet holding the relevant coins) answers these lookups. */
#ifndef RUPX_UTXO_VIEW_H
#define RUPX_UTXO_VIEW_H

#include <stddef.h>
#include <stdint.h>

/* An unspent output and where it was created. */
typedef struct {
    uint64_t amount;
    uint8_t type;
    uint8_t payload[80];
    size_t payload_len;
    uint32_t height;     /* height of the block that created it */
    int is_coinbase;
} rupx_coin;

typedef struct {
    /* Return 1 and fill *out if (txid, index) is unspent, else 0. */
    int (*get_coin)(void *ctx, const uint8_t txid[32], uint32_t index, rupx_coin *out);
    /* Median-time-past at height h (SPEC.md §5); h may be 0. */
    uint64_t (*mtp)(void *ctx, uint32_t height);
    void *ctx;
} rupx_utxo_view;

#endif
