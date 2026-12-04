/* Partially-signed transactions (T102, SPEC.md §7): a payment out of an arrangement, carried
 * between co-signers by file or QR, collecting signatures until it can be finalised. Every
 * signature in a parsed PST has been verified, so a co-signer can never be handed a forged one. */
#ifndef RUPX_PST_H
#define RUPX_PST_H

#include <stddef.h>
#include <stdint.h>

#include "rupx/tx.h"
#include "templates.h"

#define RUPX_PST_MAX_IN 64
#define RUPX_PST_MAX_OUT 16

typedef struct {
    uint8_t pk[32], sig[64];
} rupx_pst_sig;

typedef struct {
    uint64_t amount;         /* the spent output (§2.6 commits to it) */
    uint8_t payload[32];     /* its script hash */
    uint8_t script[RUPX_TPL_MAX_SCRIPT];
    size_t script_len;
    rupx_tpl tpl;
    int path;
    int has_preimage;
    uint8_t preimage[32];
    rupx_pst_sig sigs[RUPX_TPL_MAX_KEYS];
    size_t n_sigs;
} rupx_pst_in;

typedef struct {
    uint8_t *tx;             /* unsigned: the full serialization with every witness empty */
    size_t tx_len;
    size_t n_in;
    rupx_pst_in in[RUPX_PST_MAX_IN];
} rupx_pst;

/* One coin locked by `script` (all inputs of a PST share one script and path). */
typedef struct {
    uint8_t txid[32];
    uint32_t index;
    uint64_t amount;
} rupx_pst_coin;

typedef struct {
    uint64_t amount;
    uint8_t type;            /* RUPX_PAY_KEY, RUPX_PAY_SCRIPT or RUPX_PAY_PQ */
    uint8_t payload[32];
} rupx_pst_out;

/* Spend all `coins` by `path`: pay `outs`, and send what is left (less the fee at fee_rate
 * paisa/byte) to change_to (its amount is ignored), or back to the same script if change_to is
 * NULL; leftovers under `dust` go to the fee. With no outs this sweeps everything to change_to.
 * *fee_out gets the fee. */
int rupx_pst_build(rupx_pst *p, const uint8_t *script, size_t script_len, int path, const uint8_t *preimage,
                   const rupx_pst_coin *coins, size_t n_coins, const rupx_pst_out *outs, size_t n_outs,
                   const rupx_pst_out *change_to, uint64_t fee_rate, uint64_t dust, uint64_t *fee_out);
int rupx_pst_serialize(const rupx_pst *p, uint8_t **out, size_t *len); /* malloc'd */
int rupx_pst_parse(rupx_pst *p, const uint8_t *buf, size_t len);
void rupx_pst_free(rupx_pst *p);
/* Add our signature wherever seckey's key may sign and has not yet. *n_signed counts them. */
int rupx_pst_sign(rupx_pst *p, const uint8_t seckey[32], size_t *n_signed);
/* Merge another copy's signatures (it must be the same transaction). */
int rupx_pst_combine(rupx_pst *dst, const rupx_pst *src);
/* Signatures still missing across all inputs (0 = ready to finalise). */
size_t rupx_pst_missing(const rupx_pst *p);
/* The signed transaction (malloc'd), ready for the network. */
int rupx_pst_finalize(const rupx_pst *p, uint8_t **raw, size_t *len);
/* Parse the unsigned transaction (for showing outputs and the fee). */
int rupx_pst_tx(const rupx_pst *p, rupx_tx *tx, rupx_txin *in, rupx_txout *out);

#endif
