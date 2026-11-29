#define _POSIX_C_SOURCE 200809L
#include "sim.h"

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "miner.h"
#include "rupx/error.h"
#include "rupx/schnorr.h"

uint64_t sim_now = 1800000000u;

uint64_t sim_clock(void) {
    return sim_now;
}

#define SIM_LATENCY 1 /* virtual seconds per hop */

typedef struct msg {
    int from;
    uint64_t at; /* deliverable from this virtual time */
    size_t len;
    uint8_t *data;
    struct msg *next;
} msg;

static msg *head[SIM_MAX_NODES], *tail[SIM_MAX_NODES];
static int up[SIM_MAX_NODES][SIM_MAX_NODES];

static void drop_between(int to, int from) {
    msg **pp = &head[to], *m;
    tail[to] = NULL;
    while ((m = *pp)) {
        if (m->from == from) {
            *pp = m->next;
            free(m->data);
            free(m);
        } else {
            tail[to] = m;
            pp = &m->next;
        }
    }
}

void sim_reset(void) {
    int i, j;
    for (i = 0; i < SIM_MAX_NODES; i++)
        for (j = 0; j < SIM_MAX_NODES; j++) {
            drop_between(i, j);
            up[i][j] = 0;
        }
}

void sim_link(int a, int b, int is_up) {
    up[a][b] = up[b][a] = is_up;
    if (!is_up) {
        drop_between(a, b);
        drop_between(b, a);
    }
}

static int my_id(const rupx_transport *t) {
    return (int)(intptr_t)t->impl - 1;
}

static rupx_transport_caps sim_caps(const rupx_transport *t) {
    rupx_transport_caps c;
    (void)t;
    c.name = "sim";
    c.bandwidth = RUPX_BW_HIGH;
    c.direction = RUPX_DIR_DUPLEX;
    c.latency = RUPX_LAT_LIVE;
    c.max_payload = RUPX_MAX_PAYLOAD;
    return c;
}

static int sim_open(rupx_transport *t, const char *cfg) {
    int id;
    if (sscanf(cfg, "id=%d", &id) != 1 || id < 0 || id >= SIM_MAX_NODES) return -1;
    t->impl = (void *)(intptr_t)(id + 1);
    return 0;
}

static int sim_send(rupx_transport *t, const char *peer, const uint8_t *env, size_t len) {
    int from = my_id(t), to;
    msg *m;
    if (sscanf(peer, "sim%d", &to) != 1 || to < 0 || to >= SIM_MAX_NODES) return -1;
    if (!up[from][to]) return -RUPX_ERR_IO; /* like a refused connection */
    if (!(m = malloc(sizeof *m)) || !(m->data = malloc(len))) { free(m); return -RUPX_ERR_IO; }
    memcpy(m->data, env, len);
    m->len = len;
    m->from = from;
    m->at = sim_now + SIM_LATENCY;
    m->next = NULL;
    if (tail[to]) tail[to]->next = m; else head[to] = m;
    tail[to] = m;
    return 0;
}

static int sim_recv(rupx_transport *t, char *peer, size_t peer_cap, uint8_t *buf, size_t cap) {
    int id = my_id(t);
    msg *m = head[id];
    int n;
    if (!m || m->at > sim_now) return 0; /* FIFO with constant latency: the head arrives first */
    head[id] = m->next;
    if (!head[id]) tail[id] = NULL;
    snprintf(peer, peer_cap, "sim%d", m->from);
    n = m->len <= cap ? (int)m->len : -RUPX_ERR_BUFFER_FULL;
    if (n > 0) memcpy(buf, m->data, m->len);
    free(m->data);
    free(m);
    return n;
}

static void sim_close(rupx_transport *t) {
    (void)t;
}

const rupx_transport_ops sim_ops = {sim_caps, sim_open, sim_send, sim_recv, sim_close};

int sim_node_open(rupx_node *n, rupx_transport *t, int id, const char *datadir) {
    char cfg[16];
    int err;
    if ((err = rupx_node_open_bare(n, RUPX_NET_REGTEST, datadir))) return err;
    n->now = sim_clock;
    n->cs.now = sim_clock;
    t->ops = &sim_ops;
    snprintf(cfg, sizeof cfg, "id=%d", id);
    if (t->ops->open(t, cfg) != 0 || rupx_node_add_transport(n, t) != 0) return RUPX_ERR_IO;
    return RUPX_OK;
}

void sim_connect(rupx_node *n, int to) {
    char addr[16];
    rupx_peer *p;
    snprintf(addr, sizeof addr, "sim%d", to);
    if ((p = rupx_node_peer(n, 0, addr, 1))) p->sent_version = 0; /* a reconnect re-handshakes */
    rupx_node_connect_via(n, 0, addr);
}

void sim_reconnect(rupx_node *a, int a_id, rupx_node *b, int b_id) {
    char addr[16];
    rupx_peer *p;
    snprintf(addr, sizeof addr, "sim%d", a_id);
    if ((p = rupx_node_peer(b, 0, addr, 1))) p->ready = p->sent_version = 0;
    snprintf(addr, sizeof addr, "sim%d", b_id);
    if ((p = rupx_node_peer(a, 0, addr, 1))) p->ready = p->sent_version = 0;
    rupx_node_connect_via(a, 0, addr);
}

int sim_mine(rupx_node *n, const uint8_t payout[32]) {
    static uint8_t blk[RUPX_MAX_BLOCK_SIZE];
    const uint8_t *txs[512];
    size_t lens[512], count = 0, len;
    uint64_t fees = 0;
    rupx_mp_entry *m;
    rupx_node_entry *tip = rupx_cs_tip(&n->cs), *e;
    uint8_t key[32];
    int err;
    for (m = n->mp.head; m && count < 512; m = m->next) {
        txs[count] = m->raw;
        lens[count++] = m->len;
        fees += m->fee;
    }
    if ((err = rupx_template_build(&n->cs, payout, txs, lens, count, fees, blk, sizeof blk, &len))) return err;
    rupx_cs_seed_key(tip, tip->ce.height + 1, key);
    if ((err = rupx_template_grind(key, blk, 100000))) return err;
    if ((err = rupx_cs_accept_block(&n->cs, blk, len, &e))) return err;
    rupx_node_relay_inv(n, NULL, 2, e->ce.hash);
    return RUPX_OK;
}

long sim_run(rupx_node **nodes, size_t n, long max_seconds, int (*done)(void *), void *ctx, void (*tick)(void *),
             void *tick_ctx) {
    uint64_t start = sim_now;
    for (;;) {
        int handled = 0;
        size_t i;
        if (done && done(ctx)) return (long)(sim_now - start);
        for (i = 0; i < n; i++) handled += rupx_node_step(nodes[i]);
        if (!handled) {
            if ((long)(sim_now - start) >= max_seconds) return -1;
            sim_now++;
            if (tick) tick(tick_ctx);
        }
    }
}

size_t sim_spend(const uint8_t sk[32], const uint8_t pk[32], const uint8_t prev[32], uint32_t idx, uint64_t amount,
                 uint64_t fee, uint8_t *out) {
    rupx_writer w;
    rupx_tx tx;
    rupx_txin tin;
    rupx_txout tout, coin;
    uint8_t sig[64] = {0}, sh[32], pkx[32];
    size_t pos;
    rupx_writer_init(&w, out, 256);
    rupx_write_varint(&w, 1); rupx_write_varint(&w, 1); rupx_write_raw(&w, prev, 32);
    rupx_write_varint(&w, idx); rupx_write_varint(&w, 0); rupx_write_varint(&w, 1);
    rupx_write_varint(&w, amount - fee); rupx_write_u8(&w, RUPX_PAY_KEY); rupx_write_raw(&w, pk, 32);
    rupx_write_varint(&w, 0); rupx_write_varint(&w, 1);
    pos = w.len + 1;
    rupx_write_bytes(&w, sig, 64);
    rupx_tx_parse(&tx, out, w.len, &tin, 1, &tout, 1);
    coin.amount = amount; coin.type = RUPX_PAY_KEY; coin.payload = pk; coin.payload_len = 32;
    rupx_sighash(&tx, &coin, 0, sh);
    rupx_schnorr_sign(sig, pkx, sh, sk, NULL);
    memcpy(out + pos, sig, 64);
    return w.len;
}

void sim_coinbase_txid(rupx_node *n, uint32_t height, uint8_t txid[32]) {
    static uint8_t buf[RUPX_MAX_BLOCK_SIZE];
    static rupx_tx t[2];
    static rupx_txin in[4];
    static rupx_txout out[4];
    rupx_block b;
    size_t len;
    rupx_cs_read_block(&n->cs, rupx_cs_at(&n->cs, height), buf, sizeof buf, &len);
    rupx_block_parse(&b, buf, len, t, 2, in, 4, out, 4);
    rupx_txid(&b.txs[0], txid);
}

void sim_txid(const uint8_t *raw, size_t len, uint8_t txid[32]) {
    rupx_tx tx;
    rupx_txin in[4];
    rupx_txout out[4];
    rupx_tx_parse(&tx, raw, len, in, 4, out, 4);
    rupx_txid(&tx, txid);
}
