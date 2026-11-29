/* Payment state machine (T070, FR-027):
 *   SIGNED_OFFLINE --broadcast/seen--> SEEN_BY_NETWORK --in a block--> CONFIRMED(n)
 *   any unconfirmed state --an input spent by another confirmed tx--> FAILED */
#ifndef RUPX_PAYSTATE_H
#define RUPX_PAYSTATE_H

#include "wallet.h"

void rupx_pay_seen(rupx_whist *h);
void rupx_pay_confirm(rupx_whist *h, uint32_t height);
/* Mark h FAILED and release its still-pending inputs back to UNSPENT. */
void rupx_pay_fail(rupx_wallet *w, rupx_whist *h);
/* Confirmations at tip (0 if not confirmed). */
uint32_t rupx_pay_confirmations(const rupx_whist *h, uint32_t tip);

#endif
