/* Fuzz SLH-DSA verification (§1.5): any pk, message and signature bytes must give OK or
 * INVALID_SIG, never a crash or out-of-bounds read. Input: pk[32] || sig[7856] || message. */
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#include "rupx/error.h"
#include "rupx/slhdsa.h"

int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size);
int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size) {
    static uint8_t sig[RUPX_SLHDSA_SIG_LEN];
    uint8_t pk[RUPX_SLHDSA_PK_LEN] = {0};
    int r;
    size_t take = size < sizeof pk ? size : sizeof pk;
    memcpy(pk, data, take);
    data += take, size -= take;
    memset(sig, 0, sizeof sig);
    take = size < sizeof sig ? size : sizeof sig;
    memcpy(sig, data, take);
    data += take, size -= take;
    r = rupx_slhdsa_verify(pk, data, size, sig);
    if (r != RUPX_OK && r != RUPX_ERR_INVALID_SIG) __builtin_trap();
    return 0;
}
