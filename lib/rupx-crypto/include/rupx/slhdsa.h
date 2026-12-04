/* SPEC.md §1.5: SLH-DSA-SHA2-128s (FIPS 205), pure mode, empty context. Clean-room; no heap, no I/O. */
#ifndef RUPX_SLHDSA_H
#define RUPX_SLHDSA_H

#include <stddef.h>
#include <stdint.h>

#define RUPX_SLHDSA_PK_LEN 32
#define RUPX_SLHDSA_SK_LEN 64
#define RUPX_SLHDSA_SIG_LEN 7856

/* seed = SK.seed || SK.prf || PK.seed (16 bytes each); sk = SK.seed || SK.prf || PK.seed || PK.root. */
void rupx_slhdsa_keygen(const uint8_t seed[48], uint8_t pk[RUPX_SLHDSA_PK_LEN], uint8_t sk[RUPX_SLHDSA_SK_LEN]);
/* Deterministic (opt_rand = PK.seed). Slow: ~2 million SHA-256 compressions. */
void rupx_slhdsa_sign(const uint8_t sk[RUPX_SLHDSA_SK_LEN], const uint8_t *msg, size_t len,
                      uint8_t sig[RUPX_SLHDSA_SIG_LEN]);
/* RUPX_OK or RUPX_ERR_INVALID_SIG. Under 2 KB of stack (measured 1.55-1.66 KB by stack painting on Cortex-M0+/M4, RV32, Xtensa). */
int rupx_slhdsa_verify(const uint8_t pk[RUPX_SLHDSA_PK_LEN], const uint8_t *msg, size_t len,
                       const uint8_t sig[RUPX_SLHDSA_SIG_LEN]);

#endif
