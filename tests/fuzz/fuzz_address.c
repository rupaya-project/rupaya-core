/* Fuzz address decoding (§7.4, §9.1): byte 0 picks the network and mode. Mode 0 decodes the rest
 * as a string (checksum and character handling); mode 1 first wraps it in a valid bech32m string
 * for that network's hrp, so the payload checks behind the checksum are reached too. */
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#include "keys.h"
#include "rupx/bech32m.h"

int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size);
int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size) {
    static const char *hrp[3] = {"rupx", "trupx", "rrupx"};
    char s[RUPX_BECH32M_MAX_LEN + 1];
    rupx_dest d;
    rupx_net net;
    if (size < 1) return 0;
    net = (rupx_net)(data[0] % 3);
    data++, size--;
    if (data[-1] & 0x80) {
        if (rupx_bech32m_encode(hrp[net], data, size, s, sizeof s)) return 0;
    } else {
        if (size > RUPX_BECH32M_MAX_LEN) return 0;
        memcpy(s, data, size);
        s[size] = 0;
    }
    (void)rupx_dest_decode(net, s, &d);
    return 0;
}
