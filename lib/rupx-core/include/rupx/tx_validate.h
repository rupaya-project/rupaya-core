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

#endif
