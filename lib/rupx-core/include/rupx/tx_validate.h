/* SPEC.md §2.4, §2.5, §2.7, §2.8: validate a non-coinbase transaction in context. */
#ifndef RUPX_TX_VALIDATE_H
#define RUPX_TX_VALIDATE_H

#include "rupx/tx.h"
#include "rupx/utxo_view.h"
#include "rupx/vm.h"

#define RUPX_COINBASE_MATURITY 180

/* coins: caller array of tx->n_in entries (filled here); spent: caller array of tx->n_in
 * entries; ws: VM workspace. On success *fee_out is set. Returns RUPX_OK or a §2/§3 error. */
int rupx_tx_validate(const rupx_tx *tx, const rupx_utxo_view *view, uint32_t height,
                     rupx_coin *coins, rupx_txout *spent, rupx_vm_workspace *ws,
                     uint64_t *fee_out);

/* The same rules split for parallel block validation: everything except the spending rules
 * (steps 1-5 and every input's relative lock; fills coins, spent and the fee), then one input's
 * §2.7 spending rule, which needs only the transaction, its spent outputs, its sighash and a VM
 * workspace.
 * A transaction is valid iff the first succeeds and every input passes the second. When several
 * rules fail, rupx_tx_validate reports the first in §2.8's order; a split caller may report
 * another failure of the same invalid transaction. */
int rupx_tx_validate_context(const rupx_tx *tx, const rupx_utxo_view *view, uint32_t height, rupx_coin *coins,
                             rupx_txout *spent, uint64_t *fee_out);
/* sighash = sighash_i (§2.6), e.g. from rupx_sighash_prefix + rupx_sighash_finish. */
int rupx_tx_check_input(const rupx_tx *tx, size_t i, const rupx_txout *spent, const uint8_t sighash[32],
                        rupx_vm_workspace *ws);

#endif
