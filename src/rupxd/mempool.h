/* Memory pool of unconfirmed transactions. Relay policy (not consensus, research.md R-7):
 * fee rate >= 10 paisa/byte, 300 MB cap with lowest-fee-rate eviction, no replacement. */
#ifndef RUPXD_MEMPOOL_H
#define RUPXD_MEMPOOL_H

#include <stddef.h>
#include <stdint.h>

#include "chainstate.h"

#define RUPX_MIN_RELAY_FEERATE 10         /* paisa per byte */
#define RUPX_MEMPOOL_MAX_BYTES (300u << 20)

typedef struct rupx_mp_entry {
    uint8_t txid[32];
    uint8_t *raw;
    size_t len;
    uint64_t fee;
    uint64_t seq;            /* arrival order: parents always precede their children */
    struct rupx_mp_entry *next;
} rupx_mp_entry;

typedef struct {
    rupx_chainstate *cs;
    rupx_mp_entry *head;     /* in arrival order */
    size_t count;
    size_t bytes;
    size_t max_bytes;        /* RUPX_MEMPOOL_MAX_BYTES unless a test lowers it */
    uint64_t next_seq;
} rupx_mempool;

void rupx_mempool_init(rupx_mempool *mp, rupx_chainstate *cs);
void rupx_mempool_free(rupx_mempool *mp);
/* Validate against the tip + pool and add. Returns RUPX_OK or the rejection reason. */
int rupx_mempool_accept(rupx_mempool *mp, const uint8_t *raw, size_t len, uint8_t txid_out[32]);
rupx_mp_entry *rupx_mempool_find(const rupx_mempool *mp, const uint8_t txid[32]);
/* A coin from the chain UTXO set or an unconfirmed pooled parent (1 = found). */
int rupx_mempool_get_coin(rupx_mempool *mp, const uint8_t txid[32], uint32_t index, rupx_coin *out);
/* A block was disconnected (reorganisation): its transactions go back ahead of the pool, and the
 * whole pool is re-validated in that order, dropping anything the reorganisation invalidated. */
void rupx_mempool_block_disconnected(rupx_mempool *mp, const rupx_block *b);
/* Remove transactions included in, or conflicting with, a newly connected block. */
void rupx_mempool_block_connected(rupx_mempool *mp, const rupx_block *b);

#endif
