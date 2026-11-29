/* Light clients (T111, SPEC.md §6.4 "Proofs"): a node started with -light keeps only headers
 * (every header's proof of work checked) and proves its own payments with Merkle proofs from FULL
 * peers. FULL nodes answer GETPROOF; both sides share the proof format. */
#ifndef RUPXD_LIGHT_H
#define RUPXD_LIGHT_H

#include "node.h"

#define RUPX_PROOF_WINDOW 144 /* blocks searched per GETPROOF */
#define RUPX_SERVICE_FULL 1u

enum { RUPX_PROOF_PENDING = 0, RUPX_PROOF_VERIFIED = 1 };

/* FULL side: the PROOF payload for txid searching from `from` (not-found form if absent). */
int rupx_light_build_proof(rupx_node *n, const uint8_t txid[32], uint32_t from, uint8_t **out, size_t *len,
                           int *found);
void rupx_light_on_getproof(rupx_node *n, rupx_peer *p, const uint8_t *pl, size_t len);
/* Light side: check a PROOF against our headers (the §6.4 rules) and record it. */
void rupx_light_on_proof(rupx_node *n, rupx_peer *p, const uint8_t *pl, size_t len);
/* Ask FULL peers (again, at most every 10 s) and return the request's record. */
rupx_proof_req *rupx_light_request(rupx_node *n, const uint8_t txid[32], uint32_t from);
/* The height of our best header chain: what a light node reports as its height. */
uint32_t rupx_light_height(const rupx_node *n);

#endif
