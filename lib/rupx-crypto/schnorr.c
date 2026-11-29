/* SPEC.md §1.5: thin wrapper over libsecp256k1 BIP340. */
#include "rupx/schnorr.h"

#include "rupx/error.h"

#include <string.h>
#include "secp256k1.h"
#include "secp256k1_extrakeys.h"
#include "secp256k1_schnorrsig.h"

int rupx_schnorr_verify(const uint8_t sig[64], const uint8_t msg[32], const uint8_t pubkey[32]) {
    secp256k1_xonly_pubkey pk;
    /* The static context supports parsing and verification without heap allocation. */
    if (!secp256k1_xonly_pubkey_parse(secp256k1_context_static, &pk, pubkey))
        return RUPX_ERR_INVALID_SIG;
    return secp256k1_schnorrsig_verify(secp256k1_context_static, sig, msg, 32, &pk)
               ? RUPX_OK
               : RUPX_ERR_INVALID_SIG;
}

#ifndef RUPX_MCU_BUILD
int rupx_schnorr_sign(uint8_t sig[64], uint8_t pubkey_out[32], const uint8_t msg[32],
                      const uint8_t seckey[32], const uint8_t aux[32]) {
    secp256k1_context *ctx = secp256k1_context_create(SECP256K1_CONTEXT_NONE);
    secp256k1_keypair kp;
    secp256k1_xonly_pubkey pk;
    int ok;
    if (!ctx) return RUPX_ERR_INVALID_KEY;
    ok = secp256k1_keypair_create(ctx, &kp, seckey) &&
         secp256k1_keypair_xonly_pub(ctx, &pk, NULL, &kp) &&
         secp256k1_xonly_pubkey_serialize(ctx, pubkey_out, &pk) &&
         secp256k1_schnorrsig_sign32(ctx, sig, msg, &kp, aux) &&
         /* Belt and braces: never return a signature that does not verify. */
         secp256k1_schnorrsig_verify(ctx, sig, msg, 32, &pk);
    /* Wipe secret material; volatile pointer so the compiler cannot drop the stores. */
    {
        volatile unsigned char *p = (volatile unsigned char *)&kp;
        size_t i;
        for (i = 0; i < sizeof kp; i++) p[i] = 0;
    }
    secp256k1_context_destroy(ctx);
    return ok ? RUPX_OK : RUPX_ERR_INVALID_KEY;
}
#endif
