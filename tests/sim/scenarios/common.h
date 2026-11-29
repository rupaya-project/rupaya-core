/* Shared scenario scaffolding: N nodes in temp dirs, a funded key, a base chain. */
#ifndef RUPX_SIM_COMMON_H
#define RUPX_SIM_COMMON_H

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "rupx/error.h"
#include "rupx/schnorr.h"
#include "sim.h"

static rupx_node nodes[SIM_MAX_NODES];
static rupx_transport sim_t[SIM_MAX_NODES];
static rupx_node *ptrs[SIM_MAX_NODES];
static char dirs[SIM_MAX_NODES][256];
static uint8_t sk[32], pk[32];
static size_t n_nodes;
static const uint64_t REWARD = 19025875190ULL;

static inline void setup(size_t n) {
    uint8_t msg[32] = {0}, sig[64];
    size_t i;
    sim_reset();
    memset(sk, 0x0d, 32);
    rupx_schnorr_sign(sig, pk, msg, sk, NULL);
    n_nodes = n;
    for (i = 0; i < n; i++) {
        snprintf(dirs[i], sizeof dirs[i], "%s/rupx_sim_%d_%zu", getenv("TMPDIR") ? getenv("TMPDIR") : ".", (int)getpid(), i);
        if (sim_node_open(&nodes[i], &sim_t[i], (int)i, dirs[i])) { fprintf(stderr, "node %zu failed\n", i); exit(1); }
        ptrs[i] = &nodes[i];
    }
}

static inline void mesh(size_t a_from, size_t a_to, int is_up) { /* links among nodes [a_from, a_to) */
    size_t i, j;
    for (i = a_from; i < a_to; i++)
        for (j = i + 1; j < a_to; j++) sim_link((int)i, (int)j, is_up);
}

static inline int all_synced(void *ctx) {
    size_t i;
    (void)ctx;
    for (i = 1; i < n_nodes; i++)
        if (nodes[i].cs.tip_height != nodes[0].cs.tip_height ||
            memcmp(rupx_cs_tip(&nodes[i].cs)->ce.hash, rupx_cs_tip(&nodes[0].cs)->ce.hash, 32) != 0)
            return 0;
    return 1;
}

/* Node 0 mines `blocks` blocks (2 virtual minutes apart) while everyone follows. */
static inline void base_chain(uint32_t blocks) {
    uint32_t b;
    size_t i;
    size_t j;
    mesh(0, n_nodes, 1);
    for (i = 0; i < n_nodes; i++) /* every pair handshakes: a real mesh */
        for (j = i + 1; j < n_nodes; j++) sim_reconnect(&nodes[j], (int)j, &nodes[i], (int)i);
    for (b = 0; b < blocks; b++) {
        sim_now += 120;
        if (sim_mine(&nodes[0], pk)) { fprintf(stderr, "base mining failed\n"); exit(1); }
    }
    if (sim_run(ptrs, n_nodes, 3600, all_synced, NULL, NULL, NULL) < 0) {
        for (i = 0; i < n_nodes; i++)
            fprintf(stderr, "node %zu: tip %u best header %u peers %zu\n", i, nodes[i].cs.tip_height,
                    nodes[i].cs.best_header->ce.height, nodes[i].n_peers);
        fprintf(stderr, "base sync failed\n");
        exit(1);
    }
}

static inline void teardown(void) {
    size_t i;
    char cmd[400];
    for (i = 0; i < n_nodes; i++) {
        rupx_node_close(&nodes[i]);
        snprintf(cmd, sizeof cmd, "rm -rf '%s'", dirs[i]);
        if (system(cmd) != 0) fprintf(stderr, "cleanup failed\n");
    }
}

static inline int coin_exists(rupx_node *n, const uint8_t *raw, size_t len) {
    uint8_t txid[32];
    rupx_coin c;
    sim_txid(raw, len, txid);
    return rupx_cs_get_coin(&n->cs, txid, 0, &c);
}

#define CHECK(cond) do { if (!(cond)) { fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); failures++; } } while (0)

#endif
