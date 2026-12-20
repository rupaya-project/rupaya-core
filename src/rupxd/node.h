/* The node: chain state + mempool + transports + peers + RPC, driven by rupx_node_step. */
#ifndef RUPXD_NODE_H
#define RUPXD_NODE_H

#include <stddef.h>
#include <stdint.h>

#include "chainstate.h"
#include "mempool.h"
#include "natpmp.h"
#include "rupx/transport.h"

#define RUPX_MAX_PEERS 128
#define RUPX_MAX_ADDRS 1000
#define RUPX_BAN_SCORE 100
#define RUPX_BAN_SECONDS 86400
#define RUPX_MAX_TRANSPORTS 12
#define RUPX_RESYNC_SECONDS 600 /* re-ask peers for headers: recovers anything missed while cut off */

typedef struct {
    char addr[RUPX_ADDR_MAX];
    size_t transport;     /* index into rupx_node.transports */
    int ready;            /* its VERSION has arrived (broadcast pseudo-peers are always ready) */
    int sent_version;
    int score;
    uint64_t banned_until;
    uint32_t height;      /* as announced in VERSION */
    uint64_t services;    /* as announced in VERSION; bit 0 = FULL (serves blocks and proofs) */
    uint64_t last_recv;   /* liveness (discovery.c): last message from it */
    uint64_t last_ping;
    uint64_t rehandshake_at; /* when a silent peer was re-handshaken, 0 if not */
    int inbound;          /* it connected to us (we did not dial it) */
} rupx_peer;

/* light.c: a payment this light node has asked FULL peers to prove. */
typedef struct {
    uint8_t txid[32];
    uint8_t block_hash[32];
    uint32_t from_height;
    uint32_t height;
    uint8_t status;      /* RUPX_PROOF_PENDING or RUPX_PROOF_VERIFIED */
    uint8_t not_found;   /* peers that searched their window and did not find it */
    uint8_t asked;       /* peers asked */
    uint64_t asked_at;
} rupx_proof_req;
#define RUPX_MAX_PROOFS 64

/* auxrpc.c: block templates handed to merge-mining pools, by the hash they commit to. */
typedef struct {
    uint8_t aux_hash[32];
    uint8_t *block;
    size_t len;
} rupx_aux_template;
#define RUPX_AUX_TEMPLATES 8

typedef struct rupx_node {
    rupx_net net;
    rupx_chainstate cs;
    rupx_mempool mp;
    rupx_transport tcp;                               /* storage for the default TCP transport */
    rupx_transport *transports[RUPX_MAX_TRANSPORTS];  /* [0] is TCP when rupx_node_open made it */
    size_t n_transports;
    uint64_t last_resync;
    uint64_t last_retry;
    size_t retry_next;
    rupx_peer peers[RUPX_MAX_PEERS];
    size_t n_peers;
    char addrs[RUPX_MAX_ADDRS][RUPX_ADDR_MAX]; /* addresses learned from PEERS messages */
    size_t n_addrs;
    size_t addr_next;     /* discovery.c: next address to dial */
    char connects[16][RUPX_ADDR_MAX]; /* -connect: dialed again whenever dropped, never shared in PEERS */
    size_t n_connects;
    uint64_t last_discovery;
    uint64_t nonce;
    int light;            /* -light: headers only, payments proved by FULL peers (light.c) */
    rupx_proof_req proofs[RUPX_MAX_PROOFS];
    size_t n_proofs;
    rupx_aux_template aux[RUPX_AUX_TEMPLATES];
    size_t aux_next;
    uint8_t *rx;          /* receive buffer */
    uint8_t *tx;          /* send buffer */
    int rpc_fd;
    char rpc_path[512];
    int stop;
    uint64_t (*now)(void);
    /* Reachability (local policy, not protocol): the router mapping, and whether a peer with a
     * public address has connected in while it held. Only then is the mapped address put in our
     * PEERS messages; it stops when the mapping ends. An -externaladdr is the operator's word and
     * is shared as before. */
    rupx_natpmp map;
    int reached;
    unsigned reached_gen;    /* map.gen when reached: a new address or a router restart voids it */
    rupx_map_state map_seen; /* last state logged */
} rupx_node;

/* listen: "ip:port" or NULL. rpc_path: Unix socket path or NULL. Opens TCP as transport 0. */
int rupx_node_open(rupx_node *n, rupx_net net, const char *datadir, const char *listen, const char *rpc_path);
/* A node with no transports yet (simulator, or transports chosen by the caller). */
int rupx_node_open_bare(rupx_node *n, rupx_net net, const char *datadir);
/* Add an already-opened transport. A BCAST_TX transport gets a standing pseudo-peer "*" to which
 * new headers and transactions are pushed. Returns its index or -1. */
int rupx_node_add_transport(rupx_node *n, rupx_transport *t);
void rupx_node_close(rupx_node *n);
int rupx_node_connect(rupx_node *n, const char *addr);                       /* over transport 0 */
int rupx_node_connect_via(rupx_node *n, size_t transport, const char *addr);
/* Process pending network and RPC input; returns the number of messages handled. */
int rupx_node_step(rupx_node *n);

/* Internals shared by peers.c, sync.c and rpc.c. */
rupx_peer *rupx_node_peer(rupx_node *n, size_t transport, const char *addr, int create);
int rupx_node_send(rupx_node *n, rupx_peer *p, uint8_t type, const uint8_t *payload, size_t len);
void rupx_node_send_version(rupx_node *n, rupx_peer *p);
void rupx_node_misbehave(rupx_node *n, rupx_peer *p, int score);
/* 1 if p is on a live two-way transport (it can answer requests). */
int rupx_node_is_live(rupx_node *n, const rupx_peer *p);
void rupx_node_relay_inv(rupx_node *n, const rupx_peer *except, uint8_t kind, const uint8_t hash[32]);
void rupx_node_handle(rupx_node *n, rupx_peer *p, uint8_t type, const uint8_t *payload, size_t len);
/* peers.c: our own mapped address ("ip:port") when it may be advertised (see `reached`); 0 if not. */
int rupx_node_advertised(rupx_node *n, char *out, size_t cap);
/* sched.c: capability-aware sending (priority, max_payload, direction). */
int rupx_sched_send(rupx_node *n, rupx_peer *p, uint8_t type, const uint8_t *payload, size_t len);
/* sync.c */
void rupx_sync_send_getheaders(rupx_node *n, rupx_peer *p, rupx_node_entry *from);
void rupx_sync_on_getheaders(rupx_node *n, rupx_peer *p, const uint8_t *payload, size_t len);
void rupx_sync_on_headers(rupx_node *n, rupx_peer *p, const uint8_t *payload, size_t len);
void rupx_sync_on_block(rupx_node *n, rupx_peer *p, const uint8_t *payload, size_t len);
void rupx_sync_request_blocks(rupx_node *n, rupx_peer *p);
/* rpc.c */
int rupx_rpc_open(rupx_node *n, const char *path);
int rupx_rpc_step(rupx_node *n);
void rupx_rpc_close(rupx_node *n);

/* main.c: the whole daemon, as rupxd runs it, until SIGINT/SIGTERM or the `stop` RPC. */
int rupxd_main(int argc, char **argv);

#endif
