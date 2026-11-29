/* SPEC.md §1.5: BIP340 Schnorr over secp256k1, wrapping libsecp256k1. */
#ifndef RUPX_SCHNORR_H
#define RUPX_SCHNORR_H

#include <stdint.h>

/* Verify: no heap (uses libsecp256k1's static context). Returns RUPX_OK or RUPX_ERR_INVALID_SIG.
 * An unparsable public key also yields RUPX_ERR_INVALID_SIG, as in BIP340 Verify. */
int rupx_schnorr_verify(const uint8_t sig[64], const uint8_t msg[32], const uint8_t pubkey[32]);

#ifndef RUPX_MCU_BUILD
/* Sign (host only; allocates a libsecp256k1 context internally).
 * aux may be NULL (BIP340 recommends 32 fresh random bytes). Also returns the x-only pubkey.
 * Returns RUPX_OK or RUPX_ERR_INVALID_KEY. */
int rupx_schnorr_sign(uint8_t sig[64], uint8_t pubkey_out[32], const uint8_t msg[32],
                      const uint8_t seckey[32], const uint8_t aux[32]);
#endif

#endif
