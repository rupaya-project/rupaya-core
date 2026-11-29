/* SPEC.md §9: silent payments (BIP352-style, RUPX tags). Host only: key generation needs a
 * randomised libsecp256k1 context. Built from libsecp256k1's public tweak/combine API only. */
#ifndef RUPX_SILENTPAY_H
#define RUPX_SILENTPAY_H

#include <stddef.h>
#include <stdint.h>

/* §9.2: input_hash and the tweak T = input_hash·A from all outpoints (36 bytes each:
 * txid || u32 LE index) and the x-only keys of eligible (PAY_KEY) inputs.
 * RUPX_ERR_SP_NOT_ELIGIBLE if there are no keys, A is infinity, or input_hash is 0. */
int rupx_sp_tweak(const uint8_t (*outpoints)[36], size_t n_outpoints, const uint8_t (*input_keys)[32],
                  size_t n_keys, uint8_t input_hash[32], uint8_t tweak[33]);

/* §9.3 sender: S = (input_hash · Σ a_i) · B_scan, with each a_i negated if its point has odd y. */
int rupx_sp_shared_send(const uint8_t (*secrets)[32], size_t n, const uint8_t input_hash[32],
                        const uint8_t b_scan_pub[33], uint8_t shared[33]);
/* §9.4 receiver: S = b_scan · T. */
int rupx_sp_shared_recv(const uint8_t b_scan[32], const uint8_t tweak[33], uint8_t shared[33]);

/* §9.3: the k-th output key x(B_spend + t_k·G) and t_k. */
int rupx_sp_output(const uint8_t shared[33], uint32_t k, const uint8_t b_spend_pub[33], uint8_t xonly[32],
                   uint8_t t_k[32]);
/* §9.4: spending key d = b_spend + t_k. */
int rupx_sp_spend_key(const uint8_t b_spend[32], const uint8_t t_k[32], uint8_t d[32]);

/* Helpers: compressed and x-only public keys of a secret key. */
int rupx_sp_pubkey(const uint8_t sk[32], uint8_t pub[33]);
int rupx_sp_xonly(const uint8_t sk[32], uint8_t xonly[32]);

#endif
