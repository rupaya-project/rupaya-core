/* Fuzz §6.1 envelope decoding as a stream: decode repeatedly until the input is used up. */
#include <stddef.h>
#include <stdint.h>

#include "rupx/envelope.h"

int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size);
int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size) {
    int net;
    for (net = 0; net < 3; net++) {
        size_t pos = 0;
        while (pos < size) {
            uint8_t type;
            const uint8_t *payload;
            size_t plen, used;
            if (rupx_envelope_decode((rupx_net)net, data + pos, size - pos, &type, &payload, &plen, &used)) break;
            if (used == 0 || used > size - pos || payload < data + pos || payload + plen > data + size)
                __builtin_trap();
            pos += used;
        }
    }
    return 0;
}
