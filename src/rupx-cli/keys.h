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
    uint8_t arrange[32], arrange_x[32];      /* §7.4: the key this wallet puts into arrangements */
    uint8_t seed[64];                        /* BIP39 seed; §9.5 post-quantum keys derive from it */
} rupx_wallet_keys;

/* What an address pays (§9.1 version 0, §7.4 versions 1, 2 and 3). */
enum { RUPX_DEST_SP = 0, RUPX_DEST_KEY = 1, RUPX_DEST_SCRIPT = 2, RUPX_DEST_PQ = 3 };
typedef struct {
    int kind;
    uint8_t B_scan[33], B_spend[33]; /* SP */
    uint8_t payload[32];             /* KEY: x-only key; SCRIPT: H_"RUPX/script"(script); PQ: SLH-DSA key */
} rupx_dest;

int rupx_keys_from_entropy(const uint8_t entropy[32], rupx_wallet_keys *k);
/* Validates the phrase (24 words, checksum). */
int rupx_keys_from_mnemonic(const char *mnemonic, rupx_wallet_keys *k);
/* Writes the 24-word phrase for entropy into out (cap >= 256). */
int rupx_keys_mnemonic(const uint8_t entropy[32], char *out, size_t cap);
void rupx_keys_wipe(rupx_wallet_keys *k);
/* §7.2: swap key i (i < 2^31): secret key and x-only public key. */
int rupx_keys_swap(const rupx_wallet_keys *k, uint32_t i, uint8_t sk[32], uint8_t x[32]);
/* §7.5: deposit key i (i < 2^31): secret key and x-only public key. */
int rupx_keys_deposit(const rupx_wallet_keys *k, uint32_t i, uint8_t sk[32], uint8_t x[32]);
/* §9.5: post-quantum key i (SLH-DSA public key and secret key). */
int rupx_keys_pq(const rupx_wallet_keys *k, uint32_t i, uint8_t pk[32], uint8_t sk[64]);

int rupx_address_encode(rupx_net net, const uint8_t B_scan[33], const uint8_t B_spend[33], char *out, size_t cap);
int rupx_address_decode(rupx_net net, const char *addr, uint8_t B_scan[33], uint8_t B_spend[33]);
int rupx_keyaddr_encode(rupx_net net, const uint8_t x[32], char *out, size_t cap);
int rupx_scriptaddr_encode(rupx_net net, const uint8_t script_hash[32], char *out, size_t cap);
int rupx_pqaddr_encode(rupx_net net, const uint8_t pk[32], char *out, size_t cap);
/* §2.1 output type for a §7.4 address version (not SP). */
uint8_t rupx_dest_output_type(int kind);
int rupx_dest_decode(rupx_net net, const char *addr, rupx_dest *d);

#endif
