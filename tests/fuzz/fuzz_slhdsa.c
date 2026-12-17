/* Fuzz SLH-DSA verification (§1.5): any pk, message and signature bytes must give OK or
 * INVALID_SIG, never a crash or out-of-bounds read. Input: pk[32] || varint(len) || msg || sig[7856],
 * the input column of slhdsa.hex's verify vectors, so the seeds reach the accept path. */
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#include "rupx/encoding.h"
#include "rupx/error.h"
#include "rupx/slhdsa.h"

int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size);
int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size) {
    static uint8_t sig[RUPX_SLHDSA_SIG_LEN];
    uint8_t pk[RUPX_SLHDSA_PK_LEN] = {0};
    const uint8_t *msg;
    size_t msg_len, take = size < sizeof pk ? size : sizeof pk;
    rupx_reader rd;
    int r;
    memcpy(pk, data, take);
    data += take, size -= take;
    rupx_reader_init(&rd, data, size);
    if (rupx_read_bytes(&rd, size, &msg, &msg_len) != RUPX_OK) msg = data, msg_len = 0, rd.pos = 0; /* no length: empty msg */
    data += rd.pos, size -= rd.pos;
    memset(sig, 0, sizeof sig);
    take = size < sizeof sig ? size : sizeof sig;
    memcpy(sig, data, take);
    r = rupx_slhdsa_verify(pk, msg, msg_len, sig);
    if (r != RUPX_OK && r != RUPX_ERR_INVALID_SIG) __builtin_trap();
    return 0;
}
