/* Spending arrangements (T103, SPEC.md §7.3): joint k-of-n, escrow (2-of-3), inheritance and
 * HTLC scripts, recognised back from their bytes, and the witness for each spend path. */
#ifndef RUPX_TEMPLATES_H
#define RUPX_TEMPLATES_H

#include <stddef.h>
#include <stdint.h>

#include "rupx/encoding.h"

#define RUPX_TPL_MAX_KEYS 16
#define RUPX_TPL_MAX_SCRIPT 700 /* 16 keys: 16 * 34 + 16 + about 60 */

enum { RUPX_TPL_JOINT = 1, RUPX_TPL_INHERIT = 2, RUPX_TPL_HTLC = 3 };
/* Spend paths. JOINT has one; INHERIT has OWNER and HEIRS; HTLC has CLAIM and REFUND. */
enum { RUPX_PATH_JOINT = 0, RUPX_PATH_OWNER = 1, RUPX_PATH_HEIRS = 2, RUPX_PATH_CLAIM = 3, RUPX_PATH_REFUND = 4 };

typedef struct {
    int kind;
    uint8_t k, n;                               /* JOINT keys, or INHERIT heirs */
    uint8_t keys[RUPX_TPL_MAX_KEYS][32];
    uint8_t owner[32];                          /* INHERIT */
    uint32_t csv;                               /* INHERIT: §2.4 relative lock value */
    uint8_t hash[32], recipient[32], refund[32]; /* HTLC: SHA-256 of the 32-byte preimage */
    uint32_t locktime;                          /* HTLC: §2.5 absolute lock for the refund */
} rupx_tpl;

/* Script bytes; returns the length, or 0 if the template is malformed or cap is too small. */
size_t rupx_tpl_script(const rupx_tpl *t, uint8_t *out, size_t cap);
/* Recognise a script produced by rupx_tpl_script (exact bytes only). */
int rupx_tpl_parse(const uint8_t *script, size_t len, rupx_tpl *out);
int rupx_tpl_path_valid(const rupx_tpl *t, int path);
/* Keys that may sign on this path and how many must. */
size_t rupx_tpl_signers(const rupx_tpl *t, int path, const uint8_t (**keys)[32], size_t *needed);
uint32_t rupx_tpl_sequence(const rupx_tpl *t, int path);
uint32_t rupx_tpl_locktime(const rupx_tpl *t, int path);
/* Upper bound on the serialized witness size for the path (for fees). */
size_t rupx_tpl_witness_bound(const rupx_tpl *t, int path, size_t script_len);

/* sig_for(ctx, pk) returns that key's 64-byte signature or NULL. Writes the §2.1 witness (items
 * then the script). Uses exactly `needed` signatures (CHECKSIGADD counts every one given). */
typedef const uint8_t *(*rupx_sig_lookup)(void *ctx, const uint8_t pk[32]);
int rupx_tpl_witness(const rupx_tpl *t, int path, const uint8_t *script, size_t script_len, rupx_sig_lookup sig_for,
                     void *ctx, const uint8_t *preimage, rupx_writer *w);

const char *rupx_tpl_kind_name(int kind);
const char *rupx_tpl_path_name(int path);
int rupx_tpl_path_from_name(const char *name);

#endif
