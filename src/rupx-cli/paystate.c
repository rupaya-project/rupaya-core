#include "paystate.h"

#include "rupx/tx.h"

void rupx_pay_seen(rupx_whist *h) {
    if (h->state == RUPX_PAY_SIGNED_OFFLINE) h->state = RUPX_PAY_SEEN;
}

void rupx_pay_confirm(rupx_whist *h, uint32_t height) {
    h->state = RUPX_PAY_CONFIRMED;
    h->height = height;
}

void rupx_pay_fail(rupx_wallet *w, rupx_whist *h) {
    static rupx_txin in[RUPX_MAX_TX_IO];
    static rupx_txout out[RUPX_MAX_TX_IO];
    rupx_tx tx;
    size_t i;
    if (h->state == RUPX_PAY_CONFIRMED || h->state == RUPX_PAY_FAILED) return;
    h->state = RUPX_PAY_FAILED;
    if (!h->raw || rupx_tx_parse(&tx, h->raw, h->raw_len, in, RUPX_MAX_TX_IO, out, RUPX_MAX_TX_IO)) return;
    for (i = 0; i < tx.n_in; i++) {
        rupx_wcoin *c = rupx_wallet_find_coin(w, tx.in[i].prev_txid, tx.in[i].prev_index);
        if (c && c->state == RUPX_COIN_PENDING) c->state = RUPX_COIN_UNSPENT;
    }
}

uint32_t rupx_pay_confirmations(const rupx_whist *h, uint32_t tip) {
    return h->state == RUPX_PAY_CONFIRMED && tip >= h->height ? tip - h->height + 1 : 0;
}
