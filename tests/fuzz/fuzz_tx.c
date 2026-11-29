/* Fuzz §2.1 transaction parsing: never crash, never read out of bounds; accepted txs re-hash. */
#include <stddef.h>
#include <stdint.h>

#include "rupx/tx.h"

int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size);
int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size) {
    static rupx_txin in[RUPX_MAX_TX_IO];
    static rupx_txout out[RUPX_MAX_TX_IO];
    rupx_tx tx;
    uint8_t id[32];
    if (rupx_tx_parse(&tx, data, size, in, RUPX_MAX_TX_IO, out, RUPX_MAX_TX_IO) == 0) {
        size_t i;
        const uint8_t *item;
        size_t len;
        rupx_txid(&tx, id);
        rupx_wtxid(&tx, id);
        if (tx.len != size || tx.base_len > size) __builtin_trap();
        for (i = 0; i < tx.n_in; i++)
            if (tx.in[i].n_items) rupx_tx_witness_item(&tx, i, tx.in[i].n_items - 1, &item, &len);
    }
    return 0;
}
