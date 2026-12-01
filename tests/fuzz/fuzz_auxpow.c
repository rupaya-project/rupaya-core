/* Fuzz §5.5 merge-mining proofs (miner-supplied, relayed with headers). Input layout matches
 * tests/vectors/auxpow.hex: aux_hash[32] chain_id[32] auxpow. */
#include <stddef.h>
#include <stdint.h>

#include "rupx/auxpow.h"

int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size);
int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size) {
    uint8_t blob[RUPX_MONERO_BLOB_MAX], seed[32];
    size_t blob_len = 0;
    if (size < 64) return 0;
    if (rupx_auxpow_check(data + 64, size - 64, data, data + 32, blob, &blob_len, seed) == 0 &&
        (blob_len == 0 || blob_len > RUPX_MONERO_BLOB_MAX))
        __builtin_trap();
    return 0;
}
