/* Wallet scanning (T069). */
#ifndef RUPX_SCAN_H
#define RUPX_SCAN_H

#include <stddef.h>
#include <stdint.h>

#include "wallet.h"

/* Apply one connected block: tweaks are the block's 65-byte records (txid || tweak[33]). */
int rupx_wallet_scan_block(rupx_wallet *w, const uint8_t *block, size_t len, uint32_t height,
                           const uint8_t *tweaks, size_t n_tweaks);

/* RPC transport for sync: argv like {"getblockhash","5"}; returns a malloc'd reply or NULL. */
typedef char *(*rupx_rpc_fn)(int argc, const char *const *argv);

/* Bring the wallet up to the node's tip (rescanning from birth after a reorg).
 * *tip_out receives the node's height. */
int rupx_wallet_sync(rupx_wallet *w, rupx_rpc_fn rpc, uint32_t *tip_out);

/* Forget what was learned from blocks and scan again from the wallet's birth on the next sync
 * (after adding an arrangement that may already hold coins). */
void rupx_wallet_rescan(rupx_wallet *w);

#endif
