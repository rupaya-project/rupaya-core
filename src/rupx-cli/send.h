/* Coin selection, silent-payment outputs and signing (T068). */
#ifndef RUPX_SEND_H
#define RUPX_SEND_H

#include <stddef.h>
#include <stdint.h>

#include "wallet.h"

#define RUPX_DEFAULT_FEERATE 20 /* paisa/byte; relay floor is 10 */
#define RUPX_DUST 1000          /* change below this goes to the fee */
#define RUPX_MAX_SEND_INPUTS 64 /* silent-payment input limit (rupx_sp_tweak) */

typedef struct {
    rupx_dest dest; /* silent-payment address, key address or arrangement (script) address */
    uint64_t amount;
} rupx_recipient;

enum { RUPX_POCKET_SPENDING = 0, RUPX_POCKET_SAVINGS = 1 };

/* Build and sign a payment at the next block height (tip + 1). On success the inputs are
 * PENDING, a SIGNED_OFFLINE history entry holds the raw tx, and *raw points into it. */
int rupx_wallet_send(rupx_wallet *w, const rupx_recipient *to, size_t n_to, uint64_t fee_rate, uint32_t tip,
                     const uint8_t **raw, size_t *raw_len, uint8_t txid[32], uint64_t *fee_out, int pocket);
/* Upper bound on a transaction's size; n_pq_in of the n_in inputs are savings inputs. */
uint64_t rupx_send_size_bound(size_t n_in, size_t n_pq_in, size_t n_out);
/* Balance of one pocket (savings = RUPX_COIN_PQ coins only). */
uint64_t rupx_wallet_balance(const rupx_wallet *w, uint32_t tip, int pocket, uint64_t *spendable, uint64_t *pending);

#endif
