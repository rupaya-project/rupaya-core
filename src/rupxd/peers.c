/* SPEC.md §6.4 handshake, message dispatch, misbehaviour scoring and relay. */
#define _POSIX_C_SOURCE 200809L
#include "node.h"
#include "discovery.h"
#include "auxrpc.h"
#include "light.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

#include "rupx/auxpow.h"
#include "rupx/envelope.h"
#include "rupx/error.h"
#include "rupx/tcp.h"

#define BUF_SIZE (RUPX_MAX_PAYLOAD + RUPX_ENVELOPE_OVERHEAD)

static uint64_t wall(void) {
    return (uint64_t)time(NULL);
}

rupx_peer *rupx_node_peer(rupx_node *n, size_t transport, const char *addr, int create) {
    size_t i;
    rupx_peer *p;
    for (i = 0; i < n->n_peers; i++)
        if (n->peers[i].transport == transport && strcmp(n->peers[i].addr, addr) == 0) return &n->peers[i];
    if (!create || n->n_peers == RUPX_MAX_PEERS || transport >= n->n_transports) return NULL;
    p = &n->peers[n->n_peers++];
    memset(p, 0, sizeof *p);
    snprintf(p->addr, sizeof p->addr, "%s", addr);
    p->transport = transport;
    p->last_recv = p->last_ping = n->now();
    {
        rupx_transport *t = n->transports[transport];
        rupx_transport_caps c = t->ops->caps(t);
        /* Broadcast and store-and-forward links (file, QR, SMS) have nobody to handshake with. */
        if (c.direction != RUPX_DIR_DUPLEX || c.latency == RUPX_LAT_STORE_FORWARD) p->ready = 1;
    }
    return p;
}

static int is_broadcast_tx(rupx_node *n, const rupx_peer *p) {
    rupx_transport *t = n->transports[p->transport];
    return t->ops->caps(t).direction == RUPX_DIR_BCAST_TX;
}

/* A live two-way link to a node that can answer (TCP, Tor, I2P, LAN, Bluetooth, sim). */
int rupx_node_is_live(rupx_node *n, const rupx_peer *p) {
    rupx_transport *t = n->transports[p->transport];
    rupx_transport_caps c = t->ops->caps(t);
    return c.direction == RUPX_DIR_DUPLEX && c.latency == RUPX_LAT_LIVE;
}

/* A dropped TCP link reconnects on the next send without a fresh VERSION; discovery.c's liveness
 * check notices the silence and re-handshakes. */
int rupx_node_send(rupx_node *n, rupx_peer *p, uint8_t type, const uint8_t *payload, size_t len) {
    return rupx_sched_send(n, p, type, payload, len);
}

void rupx_node_misbehave(rupx_node *n, rupx_peer *p, int score) {
    p->score += score;
    if (p->score >= RUPX_BAN_SCORE) {
        p->banned_until = n->now() + RUPX_BAN_SECONDS;
        p->ready = 0;
    }
}

void rupx_node_relay_inv(rupx_node *n, const rupx_peer *except, uint8_t kind, const uint8_t hash[32]) {
    uint8_t inv[1 + 1 + 32];
    size_t i;
    inv[0] = 1;
    inv[1] = kind;
    memcpy(inv + 2, hash, 32);
    for (i = 0; i < n->n_peers; i++) {
        rupx_peer *p = &n->peers[i];
        if (p == except || !p->ready) continue;
        if (!is_broadcast_tx(n, p) && !rupx_node_is_live(n, p)) continue; /* store-and-forward: never pushed to */
        if (!is_broadcast_tx(n, p)) {
            rupx_node_send(n, p, RUPX_MSG_INV, inv, sizeof inv);
        } else if (kind == 2) { /* nobody can ask a broadcast link for data: push the header */
            rupx_node_entry *e = rupx_cs_find(&n->cs, hash);
            uint8_t h[1 + RUPX_HEADER_LEN + 3 + RUPX_AUXPOW_MAX];
            size_t used;
            if (!e || !(used = rupx_cs_wire_header(e, h + 1, sizeof h - 1))) continue;
            h[0] = 1;
            rupx_node_send(n, p, RUPX_MSG_HEADERS, h, 1 + used);
        } else {                 /* ... and the transaction itself */
            rupx_mp_entry *m = rupx_mempool_find(&n->mp, hash);
            if (m) rupx_node_send(n, p, RUPX_MSG_TX, m->raw, m->len);
        }
    }
}

void rupx_node_send_version(rupx_node *n, rupx_peer *p) {
    static const char agent[] = "rupxd:0.1.0";
    uint8_t buf[128];
    rupx_writer w;
    rupx_writer_init(&w, buf, sizeof buf);
    rupx_write_u32(&w, 1);
    rupx_write_u64(&w, n->light ? 0 : RUPX_SERVICE_FULL); /* §6.4 services */
    rupx_write_u64(&w, n->now());
    rupx_write_varint(&w, n->cs.tip_height);
    rupx_write_bytes(&w, (const uint8_t *)agent, sizeof agent - 1);
    rupx_write_u64(&w, n->nonce);
    if (rupx_node_send(n, p, RUPX_MSG_VERSION, buf, w.len) == RUPX_OK) p->sent_version = 1;
}

int rupx_node_connect(rupx_node *n, const char *addr) {
    return rupx_node_connect_via(n, 0, addr);
}

int rupx_node_connect_via(rupx_node *n, size_t transport, const char *addr) {
    rupx_peer *p = rupx_node_peer(n, transport, addr, 1);
    if (!p) return RUPX_ERR_CAPACITY;
    rupx_node_send_version(n, p);
    return p->sent_version ? RUPX_OK : RUPX_ERR_IO;
}

/* A dotted IPv4 that is not private: the only kind of address that proves we can be reached. */
static int public_ipv4(const char *addr) {
    size_t hl = strspn(addr, "0123456789.");
    return hl > 0 && (addr[hl] == ':' || addr[hl] == '\0') && !rupx_addr_is_private(addr);
}

int rupx_node_advertised(rupx_node *n, char *out, size_t cap) {
    rupx_natpmp_external(&n->map, out, (unsigned)cap);
    return n->reached && n->reached_gen == n->map.gen && n->map.state == RUPX_MAP_MAPPED && out[0] && public_ipv4(out);
}

static void send_peers(rupx_node *n, rupx_peer *p) {
    rupx_writer w;
    size_t i, count = n->n_addrs;
    char self[RUPX_ADDR_MAX];
    int own = rupx_node_advertised(n, self, sizeof self);
    for (i = 0; own && i < n->n_addrs; i++) own = strcmp(n->addrs[i], self) != 0; /* already listed */
    if (own && count == RUPX_MAX_ADDRS) count--; /* §6.4: at most 1,000; ours takes the last place */
    rupx_writer_init(&w, n->tx + BUF_SIZE / 2, BUF_SIZE / 2);
    rupx_write_varint(&w, count + (own ? 1 : 0));
    for (i = 0; i < count; i++) rupx_write_bytes(&w, (const uint8_t *)n->addrs[i], strlen(n->addrs[i]));
    if (own) rupx_write_bytes(&w, (const uint8_t *)self, strlen(self));
    if (!w.err) {
        /* Copy out of the send buffer's upper half before rupx_node_send reuses the buffer. */
        uint8_t *copy = malloc(w.len);
        if (copy) {
            memcpy(copy, w.data, w.len);
            rupx_node_send(n, p, RUPX_MSG_PEERS, copy, w.len);
            free(copy);
        }
    }
}

static void on_version(rupx_node *n, rupx_peer *p, const uint8_t *pl, size_t len) {
    rupx_reader r;
    uint32_t proto;
    uint64_t services, t, height, nonce;
    const uint8_t *agent;
    size_t alen;
    rupx_reader_init(&r, pl, len);
    rupx_read_u32(&r, &proto);
    rupx_read_u64(&r, &services);
    rupx_read_u64(&r, &t);
    rupx_read_varint(&r, &height);
    rupx_read_bytes(&r, 64, &agent, &alen);
    rupx_read_u64(&r, &nonce);
    if (r.err || rupx_reader_remaining(&r)) {
        rupx_node_misbehave(n, p, 20);
        return;
    }
    if (nonce == n->nonce) { /* connected to ourselves */
        p->banned_until = UINT64_MAX;
        return;
    }
    /* A VERSION from a peer we already treat as ready is a re-handshake (it restarted, or its
     * link dropped): answer with ours so both sides are ready again. */
    if (!p->sent_version || p->ready) rupx_node_send_version(n, p);
    p->ready = 1;
    /* Someone outside came in while the router held our port: the mapping works, say so. Not
     * checked: that the connection arrived on the mapped port (a node with a public interface or a
     * VPN could be reached another way). That only makes us advertise an address that may not
     * work; peers that cannot reach it drop it like any dead address. */
    if (!n->reached && p->inbound && n->map.state == RUPX_MAP_MAPPED && public_ipv4(p->addr) &&
        strcmp(n->transports[p->transport]->ops->caps(n->transports[p->transport]).name, "tcp") == 0) {
        size_t i;
        n->reached = 1;
        n->reached_gen = n->map.gen;
        /* PEERS goes out at handshake only: tell the peers we already have (seeds above all), so
         * they pass us on to the nodes that come to them. */
        for (i = 0; i < n->n_peers; i++)
            if (&n->peers[i] != p && n->peers[i].ready && rupx_node_is_live(n, &n->peers[i]) &&
                n->peers[i].banned_until <= n->now())
                send_peers(n, &n->peers[i]);
    }
    p->height = (uint32_t)height;
    p->services = services;
    send_peers(n, p);
    rupx_sync_send_getheaders(n, p, rupx_cs_tip(&n->cs));
    /* Announce our mempool: a payment signed while offline spreads as soon as any link returns. */
    if (n->mp.count) {
        size_t cap = 1 + 3 + 1000 * 33, k = 0;
        uint8_t *inv = malloc(cap);
        rupx_mp_entry *m;
        rupx_writer w;
        if (inv) {
            uint8_t body[1000 * 33];
            for (m = n->mp.head; m && k < 1000; m = m->next, k++) {
                body[k * 33] = 1;
                memcpy(body + k * 33 + 1, m->txid, 32);
            }
            rupx_writer_init(&w, inv, cap);
            rupx_write_varint(&w, k);
            rupx_write_raw(&w, body, k * 33);
            rupx_node_send(n, p, RUPX_MSG_INV, inv, w.len);
            free(inv);
        }
    }
}

static void on_inv(rupx_node *n, rupx_peer *p, const uint8_t *pl, size_t len, int getdata) {
    rupx_reader r;
    uint64_t count, i;
    int want_headers = 0;
    rupx_reader_init(&r, pl, len);
    if (rupx_read_varint(&r, &count) || count > 1000 || rupx_reader_remaining(&r) != count * 33) {
        rupx_node_misbehave(n, p, 20);
        return;
    }
    for (i = 0; i < count; i++) {
        const uint8_t *item = pl + r.pos + i * 33, *hash = item + 1;
        if (getdata) {
            if (item[0] == 2) {
                rupx_node_entry *e = rupx_cs_find(&n->cs, hash);
                size_t blen;
                if (e && (e->status & RUPX_ENTRY_DATA) &&
                    rupx_cs_read_block(&n->cs, e, n->rx, RUPX_MAX_BLOCK_SIZE, &blen) == RUPX_OK)
                    rupx_node_send(n, p, RUPX_MSG_BLOCK, n->rx, blen);
            } else if (item[0] == 1) {
                rupx_mp_entry *m = rupx_mempool_find(&n->mp, hash);
                if (m) rupx_node_send(n, p, RUPX_MSG_TX, m->raw, m->len);
            }
        } else if (item[0] == 2 && !rupx_cs_find(&n->cs, hash)) {
            want_headers = 1; /* headers first: learn the header chain before the block */
        } else if (item[0] == 1 && !rupx_mempool_find(&n->mp, hash)) {
            uint8_t req[34];
            req[0] = 1;
            memcpy(req + 1, item, 33);
            rupx_node_send(n, p, RUPX_MSG_GETDATA, req, sizeof req);
        }
    }
    if (want_headers) rupx_sync_send_getheaders(n, p, rupx_cs_tip(&n->cs));
}

static void on_tx(rupx_node *n, rupx_peer *p, const uint8_t *pl, size_t len) {
    uint8_t txid[32];
    int err = rupx_mempool_accept(&n->mp, pl, len, txid);
    if (err == RUPX_OK) {
        rupx_node_relay_inv(n, p, 1, txid);
        return;
    }
    switch (err) { /* policy or timing, not misbehaviour */
    case RUPX_ERR_ALREADY_KNOWN: case RUPX_ERR_MEMPOOL_CONFLICT: case RUPX_ERR_FEE_TOO_LOW:
    case RUPX_ERR_MISSING_INPUT: case RUPX_ERR_IMMATURE: case RUPX_ERR_LOCKED: case RUPX_ERR_MEMPOOL_FULL:
    case RUPX_ERR_IO:
        return;
    default:
        rupx_node_misbehave(n, p, RUPX_BAN_SCORE);
    }
}

static void on_peers(rupx_node *n, rupx_peer *p, const uint8_t *pl, size_t len) {
    rupx_reader r;
    uint64_t count, i;
    rupx_reader_init(&r, pl, len);
    if (rupx_read_varint(&r, &count) || count > RUPX_MAX_ADDRS) {
        rupx_node_misbehave(n, p, 20);
        return;
    }
    for (i = 0; i < count; i++) {
        const uint8_t *a;
        size_t alen, j;
        int known = 0;
        if (rupx_read_bytes(&r, RUPX_ADDR_MAX - 1, &a, &alen)) {
            rupx_node_misbehave(n, p, 20);
            return;
        }
        for (j = 0; j < n->n_addrs; j++)
            if (strlen(n->addrs[j]) == alen && memcmp(n->addrs[j], a, alen) == 0) known = 1;
        if (!known && n->net != RUPX_NET_REGTEST) { /* policy, not §6.4: a home address is no use to anyone */
            char s[RUPX_ADDR_MAX];
            memcpy(s, a, alen);
            s[alen] = '\0';
            known = rupx_addr_is_private(s);
        }
        if (!known && n->n_addrs < RUPX_MAX_ADDRS) {
            memcpy(n->addrs[n->n_addrs], a, alen);
            n->addrs[n->n_addrs++][alen] = '\0';
        }
    }
}

void rupx_node_handle(rupx_node *n, rupx_peer *p, uint8_t type, const uint8_t *pl, size_t len) {
    if (p->banned_until > n->now()) return;
    if (type == RUPX_MSG_VERSION) {
        on_version(n, p, pl, len);
        return;
    }
    if (!p->ready) return; /* nothing before VERSION */
    switch (type) {
    case RUPX_MSG_PING:
        if (len == 8) rupx_node_send(n, p, RUPX_MSG_PONG, pl, 8);
        else rupx_node_misbehave(n, p, 20);
        break;
    case RUPX_MSG_PONG: break;
    case RUPX_MSG_INV: on_inv(n, p, pl, len, 0); break;
    case RUPX_MSG_GETDATA: on_inv(n, p, pl, len, 1); break;
    case RUPX_MSG_GETHEADERS: rupx_sync_on_getheaders(n, p, pl, len); break;
    case RUPX_MSG_HEADERS: rupx_sync_on_headers(n, p, pl, len); break;
    case RUPX_MSG_TX: if (!n->light) on_tx(n, p, pl, len); break;   /* a light node has no UTXO set */
    case RUPX_MSG_BLOCK: if (!n->light) rupx_sync_on_block(n, p, pl, len); break;
    case RUPX_MSG_GETPROOF: rupx_light_on_getproof(n, p, pl, len); break;
    case RUPX_MSG_PROOF: if (n->light) rupx_light_on_proof(n, p, pl, len); break;
    case RUPX_MSG_PEERS: on_peers(n, p, pl, len); break;
    default: break; /* §6.1: unknown and reserved types are ignored */
    }
}

static void on_block_connected(void *ctx, const rupx_block *b) {
    rupx_mempool_block_connected(ctx, b);
}

static void on_block_disconnected(void *ctx, const rupx_block *b) {
    rupx_mempool_block_disconnected(ctx, b);
}

int rupx_node_add_transport(rupx_node *n, rupx_transport *t) {
    size_t idx;
    if (n->n_transports == RUPX_MAX_TRANSPORTS) return -1;
    idx = n->n_transports++;
    n->transports[idx] = t;
    if (t->ops->caps(t).direction == RUPX_DIR_BCAST_TX) rupx_node_peer(n, idx, "*", 1);
    return (int)idx;
}

int rupx_node_open_bare(rupx_node *n, rupx_net net, const char *datadir) {
    FILE *f;
    int err;
    memset(n, 0, sizeof *n);
    n->net = net;
    n->now = wall;
    n->rpc_fd = -1;
    n->map.fd = -1;
    if (!(n->rx = malloc(BUF_SIZE)) || !(n->tx = malloc(BUF_SIZE))) return RUPX_ERR_IO;
    if ((err = rupx_cs_open(&n->cs, net, datadir))) return err;
    rupx_mempool_init(&n->mp, &n->cs);
    n->cs.on_connect = on_block_connected;
    n->cs.on_disconnect = on_block_disconnected;
    n->cs.hook_ctx = &n->mp;
    /* Random nonce for self-connection detection. */
    if ((f = fopen("/dev/urandom", "rb"))) {
        if (fread(&n->nonce, sizeof n->nonce, 1, f) != 1) n->nonce = (uint64_t)time(NULL) ^ (uint64_t)getpid();
        fclose(f);
    }
    return RUPX_OK;
}

int rupx_node_open(rupx_node *n, rupx_net net, const char *datadir, const char *listen, const char *rpc_path) {
    static const char *const names[3] = {"mainnet", "testnet", "regtest"};
    char cfg[128];
    int err;
    if ((err = rupx_node_open_bare(n, net, datadir))) return err;
    n->tcp.ops = &rupx_tcp_ops;
    if (listen)
        snprintf(cfg, sizeof cfg, "net=%s;listen=%s", names[net], listen);
    else
        snprintf(cfg, sizeof cfg, "net=%s", names[net]);
    if (n->tcp.ops->open(&n->tcp, cfg) != 0 || rupx_node_add_transport(n, &n->tcp) != 0) return RUPX_ERR_IO;
    if (rpc_path && (err = rupx_rpc_open(n, rpc_path))) return err;
    return RUPX_OK;
}

int rupx_node_step(rupx_node *n) {
    char addr[RUPX_ADDR_MAX];
    int handled = 0, k;
    size_t ti;
    /* Every 30 s: re-request blocks that were asked for but never arrived (a peer may have been
     * asked for blocks it did not have yet). */
    if (n->now() >= n->last_retry + 30) {
        size_t i;
        n->last_retry = n->now();
        for (i = 0; i < n->n_peers; i++) { /* next eligible peer after the last one tried */
            rupx_peer *p = &n->peers[(n->retry_next + i) % n->n_peers];
            if (p->ready && p->banned_until <= n->now() && rupx_node_is_live(n, p)) {
                rupx_sync_request_blocks(n, p); /* only blocks whose earlier request timed out */
                n->retry_next = (n->retry_next + i + 1) % n->n_peers;
                break;
            }
        }
    }
    rupx_discovery_step(n);
    /* Lost, or the address changed or the router restarted: not advertised until reached again. */
    if (n->map.state != RUPX_MAP_MAPPED || n->reached_gen != n->map.gen) n->reached = 0;
    if (n->map.fd >= 0 && n->map.state != RUPX_MAP_OFF) {
        char ext[RUPX_ADDR_MAX];
        rupx_natpmp_step(&n->map, rupx_natpmp_now_ms());
        if (n->map.state != n->map_seen && n->map.state != RUPX_MAP_TRYING) {
            rupx_natpmp_external(&n->map, ext, sizeof ext);
            if (n->map.state == RUPX_MAP_MAPPED)
                printf("rupxd: router mapped %s (%s); waiting for a peer to connect in\n", ext, n->map.pcp ? "PCP" : "NAT-PMP");
            else
                printf("rupxd: no port mapping from the router (result %d); others cannot connect in\n", n->map.last_result);
            fflush(stdout);
        }
        n->map_seen = n->map.state;
    }
    /* Periodic re-sync with every handshaken duplex peer. */
    if (n->now() >= n->last_resync + RUPX_RESYNC_SECONDS) {
        size_t i;
        n->last_resync = n->now();
        for (i = 0; i < n->n_peers; i++)
            if (n->peers[i].ready && rupx_node_is_live(n, &n->peers[i]) && n->peers[i].banned_until <= n->now())
                rupx_sync_send_getheaders(n, &n->peers[i], rupx_cs_tip(&n->cs));
    }
    for (ti = 0; ti < n->n_transports; ti++)
    for (k = 0; k < 64; k++) {
        rupx_transport *t = n->transports[ti];
        int len = t->ops->recv(t, addr, sizeof addr, n->rx, BUF_SIZE);
        uint8_t type;
        const uint8_t *payload;
        size_t plen, used;
        rupx_peer *p;
        if (len <= 0) break;
        if (!(p = rupx_node_peer(n, ti, addr, 0))) {
            if (!(p = rupx_node_peer(n, ti, addr, 1))) continue;
            p->inbound = 1; /* first heard from, never dialed */
        }
        if (rupx_envelope_decode(n->net, n->rx, (size_t)len, &type, &payload, &plen, &used) != RUPX_OK) continue;
        p->last_recv = n->now();
        p->rehandshake_at = 0;
        /* Handlers may reuse n->rx (e.g. to load a block), so work on a private copy. */
        {
            uint8_t *copy = malloc(plen ? plen : 1);
            if (!copy) break;
            memcpy(copy, payload, plen);
            rupx_node_handle(n, p, type, copy, plen);
            free(copy);
        }
        handled++;
    }
    if (n->rpc_fd >= 0) handled += rupx_rpc_step(n);
    return handled;
}

void rupx_node_close(rupx_node *n) {
    rupx_natpmp_close(&n->map); /* asks the router once to forget the port; not waited for */
    rupx_rpc_close(n);
    rupx_aux_free(n);
    if (n->tcp.ops && n->tcp.impl) n->tcp.ops->close(&n->tcp); /* other transports belong to the caller */
    rupx_mempool_free(&n->mp);
    rupx_cs_close(&n->cs);
    free(n->rx);
    free(n->tx);
}
