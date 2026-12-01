/* Fuzz §7.1 partially-signed transactions (received from other people), then the steps a wallet
 * runs on one: show its transaction, count missing signatures, combine with itself, finalize. */
#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>

#include "pst.h"

int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size);
int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size) {
    static rupx_txin in[RUPX_PST_MAX_IN];
    static rupx_txout out[RUPX_PST_MAX_OUT];
    rupx_pst p, q;
    rupx_tx tx;
    uint8_t *raw;
    size_t len;
    if (rupx_pst_parse(&p, data, size)) return 0;
    if (rupx_pst_parse(&q, data, size)) __builtin_trap(); /* parsing is deterministic */
    (void)rupx_pst_tx(&p, &tx, in, out);
    (void)rupx_pst_missing(&p);
    (void)rupx_pst_combine(&p, &q);
    if (rupx_pst_finalize(&p, &raw, &len) == 0) free(raw);
    if (rupx_pst_serialize(&p, &raw, &len) == 0) free(raw);
    rupx_pst_free(&p);
    rupx_pst_free(&q);
    return 0;
}
