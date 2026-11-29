/* Fuzz §4.3 block parsing and context-free checks. */
#include <stddef.h>
#include <stdint.h>

#include "rupx/block.h"

int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size);
int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size) {
    static rupx_tx txs[4096];
    static rupx_txin in[8192];
    static rupx_txout out[8192];
    rupx_block b;
    uint8_t h[32];
    if (rupx_block_parse(&b, data, size, txs, 4096, in, 8192, out, 8192) == 0) rupx_block_hash(&b.header, h);
    return 0;
}
