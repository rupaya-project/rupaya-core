/* Fuzz the §3 VM: input is a witness serialization; locktime/sequence derived from its first bytes. */
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#include "rupx/vm.h"

int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size);
int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size) {
    static rupx_vm_workspace ws;
    uint8_t sighash[32] = {0};
    rupx_vm_ctx ctx;
    ctx.sighash = sighash;
    ctx.locktime = size > 0 ? (uint64_t)data[0] * 1000u : 0;
    ctx.sequence = size > 1 ? (uint32_t)data[1] << 16 : 0;
    if (size >= 32) memcpy(sighash, data + size - 32, 32);
    rupx_vm_run(&ws, &ctx, data, size);
    return 0;
}
