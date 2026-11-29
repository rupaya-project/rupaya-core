/* Wallet state (in memory) and its encrypted file (T066). */
#ifndef RUPX_WALLET_H
#define RUPX_WALLET_H

#include <stddef.h>
#include <stdint.h>

#include "keys.h"

enum { RUPX_COIN_SP = 0, RUPX_COIN_MINING = 1 };                     /* how its key is derived */
enum { RUPX_COIN_UNSPENT = 0, RUPX_COIN_PENDING = 1, RUPX_COIN_SPENT = 2 };
/* Payment states (FR-027, data-model.md) */
enum { RUPX_PAY_SIGNED_OFFLINE = 0, RUPX_PAY_SEEN = 1, RUPX_PAY_CONFIRMED = 2, RUPX_PAY_FAILED = 3 };

typedef struct {
    uint8_t txid[32];
    uint32_t index;
    uint64_t amount;
    uint8_t kind;        /* RUPX_COIN_SP: key = b_spend + tweak; RUPX_COIN_MINING: key = mining key */
    uint8_t tweak[32];
    uint8_t x[32];       /* the output's x-only key */
    uint32_t height;
    uint8_t is_coinbase;
    uint8_t state;
} rupx_wcoin;

typedef struct {
    uint8_t txid[32];
    uint8_t state;
    uint8_t outgoing;    /* 1 if we created it */
    uint32_t height;     /* when confirmed */
    int64_t delta;       /* net change to our balance, paisa */
    uint64_t fee;
    uint8_t *raw;        /* our own transactions, so they can be rebroadcast */
    size_t raw_len;
} rupx_whist;

typedef struct {
    rupx_net net;
    rupx_wallet_keys keys;
    uint32_t birth_height;
    uint32_t scan_height;
    uint8_t scan_hash[32];
    rupx_wcoin *coins;
    size_t n_coins, cap_coins;
    rupx_whist *hist;
    size_t n_hist, cap_hist;
} rupx_wallet;

#define RUPX_WALLET_KDF_ITERS 210000u
#define RUPX_MAX_TX_SIZE_WALLET 1000000u

int rupx_wallet_init(rupx_wallet *w, rupx_net net, const uint8_t entropy[32], uint32_t birth_height);
void rupx_wallet_free(rupx_wallet *w);
int rupx_wallet_save(const rupx_wallet *w, const char *path, const char *passphrase);
/* RUPX_ERR_BAD_PASSPHRASE if the passphrase is wrong or the file was tampered with. */
int rupx_wallet_load(rupx_wallet *w, const char *path, const char *passphrase);

rupx_wcoin *rupx_wallet_add_coin(rupx_wallet *w);
rupx_whist *rupx_wallet_add_hist(rupx_wallet *w);
rupx_whist *rupx_wallet_find_hist(rupx_wallet *w, const uint8_t txid[32]);
rupx_wcoin *rupx_wallet_find_coin(rupx_wallet *w, const uint8_t txid[32], uint32_t index);

const char *rupx_pay_state_name(uint8_t state);

#endif
