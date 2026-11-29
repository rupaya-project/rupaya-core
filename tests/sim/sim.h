/* Deterministic network simulator (T082): virtual clock, in-memory duplex transport with links
 * that can be cut and restored, helpers to mine and to build payments. Single-threaded. */
#ifndef RUPX_SIM_H
#define RUPX_SIM_H

#include <stddef.h>
#include <stdint.h>

#include "node.h"

#define SIM_MAX_NODES 16

extern uint64_t sim_now;
uint64_t sim_clock(void);
extern const rupx_transport_ops sim_ops;      /* config "id=N"; peers are "simM" */
extern const rupx_transport_ops sim_tiny_ops; /* mock TINY broadcast link: config "dir=tx" or "dir=rx" */
extern unsigned sim_tiny_sent;                /* envelopes put on the tiny link */

void sim_reset(void);
void sim_link(int a, int b, int up); /* symmetric; cutting a link drops what was in flight */

/* Open node `id` with a sim transport (index 0) and the virtual clock; datadir is created. */
int sim_node_open(rupx_node *n, rupx_transport *t, int id, const char *datadir);
void sim_connect(rupx_node *n, int to); /* handshake with node `to` over transport 0 */
/* A fresh connection between a and b: both forget the old handshake (as a new TCP connection
 * would), then a sends VERSION. */
void sim_reconnect(rupx_node *a, int a_id, rupx_node *b, int b_id);

/* Mine one block on n's tip from its mempool, accept it and relay it. */
int sim_mine(rupx_node *n, const uint8_t payout[32]);

/* Step the nodes until done(ctx) holds, advancing the clock 1 s whenever all are idle and
 * calling tick(tick_ctx) after each advance. Returns virtual seconds elapsed, or -1 on timeout. */
long sim_run(rupx_node **nodes, size_t n, long max_seconds, int (*done)(void *), void *ctx, void (*tick)(void *),
             void *tick_ctx);

/* A signed 1-in/1-out PAY_KEY payment spending (prev, idx) worth `amount` back to pk. */
size_t sim_spend(const uint8_t sk[32], const uint8_t pk[32], const uint8_t prev[32], uint32_t idx, uint64_t amount,
                 uint64_t fee, uint8_t *out);
void sim_coinbase_txid(rupx_node *n, uint32_t height, uint8_t txid[32]);
void sim_txid(const uint8_t *raw, size_t len, uint8_t txid[32]);

#endif
