/* Wallet keys (SPEC.md §9.1): BIP39 24-word phrase -> seed -> BIP32 hardened keys -> address. */
#ifndef RUPX_WALLET_KEYS_H
#define RUPX_WALLET_KEYS_H

#include <stddef.h>
#include <stdint.h>

#include "rupx/envelope.h"

#define RUPX_COIN_TYPE 7865u /* unregistered SLIP-44 value; matches the mainnet port */
#define RUPX_ADDRESS_MAX 128

typedef struct {
    uint8_t entropy[32];
    uint8_t spend[32], scan[32], mining[32]; /* secret keys */
    uint8_t B_spend[33], B_scan[33];         /* compressed public keys */
    uint8_t mining_x[32];                    /* x-only key that coinbase payouts use */
} rupx_wallet_keys;

int rupx_keys_from_entropy(const uint8_t entropy[32], rupx_wallet_keys *k);
/* Validates the phrase (24 words, checksum). */
int rupx_keys_from_mnemonic(const char *mnemonic, rupx_wallet_keys *k);
/* Writes the 24-word phrase for entropy into out (cap >= 256). */
int rupx_keys_mnemonic(const uint8_t entropy[32], char *out, size_t cap);
void rupx_keys_wipe(rupx_wallet_keys *k);

int rupx_address_encode(rupx_net net, const uint8_t B_scan[33], const uint8_t B_spend[33], char *out, size_t cap);
int rupx_address_decode(rupx_net net, const char *addr, uint8_t B_scan[33], uint8_t B_spend[33]);

#endif
