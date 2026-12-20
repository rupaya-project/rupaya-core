/* Wallet state (in memory) and its encrypted file (T066). */
#ifndef RUPX_WALLET_H
#define RUPX_WALLET_H

#include <stddef.h>
#include <stdint.h>

#include "keys.h"

/* How a coin is spent: SP = b_spend + tweak; MINING = mining key; KEY = arrangement key (paid to
 * our key address); SCRIPT = an arrangement output (x holds its script hash), never in balance. */
enum { RUPX_COIN_SP = 0, RUPX_COIN_MINING = 1, RUPX_COIN_SCRIPT = 2, RUPX_COIN_KEY = 3,
       RUPX_COIN_PQ = 4, /* savings: x = SLH-DSA public key, tweak[0..3] = key index (u32 LE) */
       RUPX_COIN_SWAP = 5, /* a claim or refund paid to swap key x (§7.2), tweak[0..3] = its index (u32 LE) */
       RUPX_COIN_DEPOSIT = 6 /* paid to deposit key x (§7.5), tweak[0..3] = its index (u32 LE) */ };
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

/* An arrangement this wallet watches (and may sign for): its script, id = H_"RUPX/script"(script). */
typedef struct {
    uint8_t id[32];
    uint8_t *script;
    size_t script_len;
    uint8_t has_preimage; /* HTLC: learned from the claim on chain (what the other swap side needs) */
    uint8_t preimage[32];
} rupx_warr;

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
    rupx_warr *arr;
    size_t n_arr, cap_arr;
    uint32_t pq_next;      /* next savings key index never handed out */
    uint32_t pq_used;      /* highest paid savings index + 1 (0: none); pq_used <= pq_next <= n_pq */
    uint8_t (*pq_pk)[32];  /* derived savings public keys 0 .. n_pq-1 (keygen is slow, so cached) */
    uint32_t n_pq;
    /* Desktop wallet: no seed and no secret key, only public savings keys 0 .. n_pq-1 imported from
     * the phone. It sees savings coins and hands out savings addresses; it can never sign. */
    uint8_t watch_only;
    uint32_t swap_next;    /* §7.2: next swap key index never handed out */
    uint8_t (*swap_x)[32]; /* derived swap public keys 0 .. n_swap-1 (memory only, not saved) */
    uint32_t n_swap;
    uint32_t deposit_next; /* §7.5: next deposit key index never handed out */
    uint32_t deposit_used; /* highest paid deposit index + 1 (0: none); deposit_used <= deposit_next */
    uint8_t (*deposit_x)[32];   /* derived deposit public keys 0 .. n_deposit-1 (memory only, not saved) */
    uint32_t *deposit_sorted;   /* indices 0 .. n_deposit-1 ordered by key, for binary search */
    uint32_t n_deposit;
} rupx_wallet;

#define RUPX_WALLET_KDF_ITERS 210000u
#define RUPX_MAX_TX_SIZE_WALLET 1000000u

int rupx_wallet_init(rupx_wallet *w, rupx_net net, const uint8_t entropy[32], uint32_t birth_height);
void rupx_wallet_free(rupx_wallet *w);
int rupx_wallet_save(const rupx_wallet *w, const char *path, const char *passphrase);
/* RUPX_ERR_BAD_PASSPHRASE if the passphrase is wrong or the file was tampered with;
 * RUPX_ERR_BAD_CONFIG for a watch-only file (it cannot sign, so signing code never sees one). */
int rupx_wallet_load(rupx_wallet *w, const char *path, const char *passphrase);
/* Loads a normal or a watch-only wallet (w->watch_only says which; a watch-only wallet's keys are all zero). */
int rupx_wallet_load_watch(rupx_wallet *w, const char *path, const char *passphrase);

rupx_wcoin *rupx_wallet_add_coin(rupx_wallet *w);
rupx_whist *rupx_wallet_add_hist(rupx_wallet *w);
rupx_whist *rupx_wallet_find_hist(rupx_wallet *w, const uint8_t txid[32]);
rupx_wcoin *rupx_wallet_find_coin(rupx_wallet *w, const uint8_t txid[32], uint32_t index);
/* Add (or find) the arrangement with this script. */
rupx_warr *rupx_wallet_add_arr(rupx_wallet *w, const uint8_t *script, size_t len);
rupx_warr *rupx_wallet_find_arr(rupx_wallet *w, const uint8_t id[32]);

/* Derive and cache savings keys until n_pq >= n. A watch-only wallet cannot: RUPX_ERR_RANGE if n > n_pq. */
int rupx_wallet_pq_extend(rupx_wallet *w, uint32_t n);
/* §9.5 look-ahead, and the gap limit: never hand out a savings key >= pq_used + RUPX_PQ_GAP. */
#define RUPX_PQ_GAP 20u
/* The savings key to hand out next: pq_next inside the gap limit, else pq_used (issued, unpaid). */
uint32_t rupx_wallet_pq_issue_index(const rupx_wallet *w);
/* 1 and *i set if pk is one of our cached savings keys. */
int rupx_wallet_pq_find(const rupx_wallet *w, const uint8_t pk[32], uint32_t *i);

/* §7.2 swap keys. issue hands out key swap_next (and advances it). find looks at keys
 * 0 .. swap_next + RUPX_SWAP_GAP - 1 and, on a hit past swap_next, moves swap_next past it, so a
 * restored wallet never hands out a key it used before. A watch-only wallet has none. */
#define RUPX_SWAP_GAP 20u
int rupx_wallet_swap_issue(rupx_wallet *w, uint32_t *i, uint8_t x[32]);
int rupx_wallet_swap_find(rupx_wallet *w, const uint8_t x[32], uint32_t *i);
int rupx_wallet_swap_secret(const rupx_wallet *w, uint32_t i, uint8_t sk[32]);

/* §7.5 deposit keys. The wallet watches 0 .. max(deposit_next, deposit_used + RUPX_DEPOSIT_LOOKAHEAD) - 1.
 * issue hands out key deposit_next (never blocked: past the window it sets *beyond). find looks a key
 * up in that window and, on a hit, raises deposit_used (and deposit_next) past it. No watch-only. */
#define RUPX_DEPOSIT_LOOKAHEAD 1000u
#define RUPX_DEPOSIT_MAX (0x80000000u - RUPX_DEPOSIT_LOOKAHEAD) /* hardened indices only */
int rupx_wallet_deposit_issue(rupx_wallet *w, uint32_t *i, uint8_t x[32], int *beyond);
int rupx_wallet_deposit_find(rupx_wallet *w, const uint8_t x[32], uint32_t *i);
int rupx_wallet_deposit_secret(const rupx_wallet *w, uint32_t i, uint8_t sk[32]);
/* The deposit public key i, deriving it if needed (i < RUPX_DEPOSIT_MAX). */
int rupx_wallet_deposit_key(rupx_wallet *w, uint32_t i, uint8_t x[32]);

const char *rupx_pay_state_name(uint8_t state);

#endif
