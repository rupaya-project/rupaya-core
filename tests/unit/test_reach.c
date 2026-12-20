/* Reachability (local policy, natpmp.h and peers.c): a node puts its own mapped address in PEERS
 * only after a peer with a public address has connected in while the router mapping holds, and
 * stops when the mapping is lost. Private addresses learned from PEERS are not kept (testnet and
 * mainnet; regtest is a chain on one machine). */
#define _POSIX_C_SOURCE 200809L
#include "node.h"
#include "light.h"
#include "rupx/encoding.h"
#include "rupx/envelope.h"
#include "rupx/error.h"
#include "rupx_test.h"

#include <arpa/inet.h>
#include <stdlib.h>
#include <unistd.h>

static uint64_t clk = 1000000;
static uint64_t now_fn(void) { return clk; }

/* A live duplex "tcp" transport that keeps the last PEERS payload it was asked to send. */
static uint8_t peers_msg[4096];
static size_t peers_len;
static int peers_sent;
static int has_self(const uint8_t *pl, size_t len);
static int self_sends; /* PEERS messages that named our own address */
static rupx_transport_caps fake_caps(const rupx_transport *t) {
    rupx_transport_caps c = {"tcp", RUPX_BW_HIGH, RUPX_DIR_DUPLEX, RUPX_LAT_LIVE, RUPX_MAX_PAYLOAD};
    (void)t;
    return c;
}
static int fake_open(rupx_transport *t, const char *c) { (void)t; (void)c; return 0; }
static int fake_send(rupx_transport *t, const char *peer, const uint8_t *env, size_t len) {
    uint8_t type;
    const uint8_t *pl;
    size_t plen, used;
    (void)t; (void)peer;
    if (rupx_envelope_decode(RUPX_NET_TESTNET, env, len, &type, &pl, &plen, &used) == RUPX_OK && type == RUPX_MSG_PEERS &&
        plen <= sizeof peers_msg) {
        memcpy(peers_msg, pl, plen);
        peers_len = plen;
        peers_sent++;
        self_sends += has_self(pl, plen);
    }
    return 0;
}
static int fake_recv(rupx_transport *t, char *p, size_t pc, uint8_t *b, size_t c) { (void)t; (void)p; (void)pc; (void)b; (void)c; return 0; }
static void fake_close(rupx_transport *t) { (void)t; }
static const rupx_transport_ops fake_ops = {fake_caps, fake_open, fake_send, fake_recv, fake_close};
static rupx_transport t_tcp = {&fake_ops, NULL, 0};

static char dir[256];
static rupx_node node;
static const char self[] = "81.2.69.5:17865";

static int has_self(const uint8_t *pl, size_t len) {
    rupx_reader r;
    uint64_t count, i;
    int found = 0;
    rupx_reader_init(&r, pl, len);
    if (rupx_read_varint(&r, &count)) return 0;
    for (i = 0; i < count; i++) {
        const uint8_t *a;
        size_t alen;
        if (rupx_read_bytes(&r, RUPX_ADDR_MAX - 1, &a, &alen)) return 0;
        found |= alen == strlen(self) && memcmp(a, self, alen) == 0;
    }
    return found;
}

/* A peer's VERSION arrives; inbound: it connected to us. Returns 1 if the PEERS we answered with
 * (the last one sent) names our own address. */
static int handshake(const char *addr, int inbound) {
    uint8_t v[64];
    rupx_writer w;
    int before = peers_sent;
    rupx_peer *p = rupx_node_peer(&node, 0, addr, 1);
    if (!p) return -1;
    p->inbound = inbound;
    rupx_writer_init(&w, v, sizeof v);
    rupx_write_u32(&w, 1);
    rupx_write_u64(&w, RUPX_SERVICE_FULL);
    rupx_write_u64(&w, clk);
    rupx_write_varint(&w, 0);
    rupx_write_bytes(&w, (const uint8_t *)"t", 1);
    rupx_write_u64(&w, node.nonce + 1);
    rupx_node_handle(&node, p, RUPX_MSG_VERSION, v, w.len);
    if (peers_sent <= before) return -1;
    return has_self(peers_msg, peers_len);
}

static void set_mapped(int on) {
    struct in_addr a;
    inet_pton(AF_INET, "81.2.69.5", &a);
    node.map.state = on ? RUPX_MAP_MAPPED : RUPX_MAP_FAILED;
    node.map.ext_ip = on ? a.s_addr : 0;
    node.map.ext_port = on ? 17865 : 0;
}

RUPX_TEST(test_never_reached_never_advertises) {
    char out[RUPX_ADDR_MAX];
    set_mapped(0); /* no mapping: even a public peer coming in proves nothing about an address */
    RUPX_CHECK_EQ_INT(handshake("8.8.4.1:50001", 1), 0);
    RUPX_CHECK_EQ_INT(node.reached, 0);
    set_mapped(1); /* the router said yes: still not advertised */
    RUPX_CHECK_EQ_INT(handshake("8.8.4.2:7865", 0), 0);   /* we dialed it: proves nothing */
    RUPX_CHECK_EQ_INT(handshake("192.168.1.20:50002", 1), 0);  /* came in, but from the home network */
    RUPX_CHECK_EQ_INT(handshake("100.64.3.3:50003", 1), 0);    /* or from inside a carrier NAT */
    RUPX_CHECK_EQ_INT(node.reached, 0);
    RUPX_CHECK_EQ_INT(rupx_node_advertised(&node, out, sizeof out), 0);
}

RUPX_TEST(test_reached_advertises_until_lost) {
    char out[RUPX_ADDR_MAX];
    int sent, ready = 0;
    size_t i;
    set_mapped(1);
    for (i = 0; i < node.n_peers; i++) ready += node.peers[i].ready;
    self_sends = 0;
    sent = peers_sent;
    RUPX_CHECK_EQ_INT(handshake("8.8.4.3:50004", 1), 1); /* a public peer came in: now we say where we are */
    RUPX_CHECK_EQ_INT(node.reached, 1);
    /* ... to it, and at once to every peer we already had (a seed passes us on). */
    RUPX_CHECK_EQ_INT(peers_sent - sent, ready + 1);
    RUPX_CHECK_EQ_INT(self_sends, ready + 1);
    RUPX_CHECK(ready >= 4);
    RUPX_CHECK_EQ_INT(rupx_node_advertised(&node, out, sizeof out), 1);
    RUPX_CHECK(strcmp(out, self) == 0);
    RUPX_CHECK_EQ_INT(handshake("8.8.4.4:7865", 0), 1); /* and to every peer after */
    /* The router restarted or the address changed (natpmp gen): the proof is void at once. */
    node.map.gen++;
    RUPX_CHECK_EQ_INT(rupx_node_advertised(&node, out, sizeof out), 0);
    rupx_node_step(&node);
    RUPX_CHECK_EQ_INT(node.reached, 0);
    RUPX_CHECK_EQ_INT(handshake("8.8.4.7:50009", 1), 1); /* a new inbound proves it again */
    set_mapped(0); /* the mapping ends: no longer advertised */
    RUPX_CHECK_EQ_INT(handshake("8.8.4.5:7865", 0), 0);
    RUPX_CHECK_EQ_INT(rupx_node_advertised(&node, out, sizeof out), 0);
    /* The node loop forgets the proof once the mapping is gone; a new mapping needs a new one. */
    rupx_node_step(&node);
    RUPX_CHECK_EQ_INT(node.reached, 0);
    set_mapped(1);
    RUPX_CHECK_EQ_INT(handshake("8.8.4.6:7865", 0), 0);
}

RUPX_TEST(test_private_peers_not_kept) {
    static const char *const in[] = {"10.0.0.1:17865", "192.168.0.7:17865", "100.64.1.1:17865", "127.0.0.1:17865",
                                     "81.2.69.20:17865", "abcdefghijklmnopqrstuvwxyz234567abcdefghijklmnopqrstuvwx.onion:7865"};
    uint8_t buf[512];
    rupx_writer w;
    size_t i, before = node.n_addrs;
    rupx_peer *p = rupx_node_peer(&node, 0, "8.8.4.3:50004", 0);
    RUPX_CHECK(p != NULL && p->ready);
    if (!p) return;
    rupx_writer_init(&w, buf, sizeof buf);
    rupx_write_varint(&w, 6);
    for (i = 0; i < 6; i++) rupx_write_bytes(&w, (const uint8_t *)in[i], strlen(in[i]));
    rupx_node_handle(&node, p, RUPX_MSG_PEERS, buf, w.len);
    RUPX_CHECK_EQ_INT((int)(node.n_addrs - before), 2);
    RUPX_CHECK(strcmp(node.addrs[before], in[4]) == 0);
    RUPX_CHECK(strcmp(node.addrs[before + 1], in[5]) == 0);
    RUPX_CHECK_EQ_INT(p->score, 0); /* policy, not misbehaviour: §6.4 allows any address */
}

int main(void) {
    char cmd[300];
    snprintf(dir, sizeof dir, "%s/rupx_reach_%d", getenv("TMPDIR") ? getenv("TMPDIR") : ".", (int)getpid());
    if (rupx_node_open_bare(&node, RUPX_NET_TESTNET, dir)) return 1;
    node.now = now_fn;
    node.last_discovery = node.last_retry = node.last_resync = clk; /* keep the dialer quiet */
    rupx_node_add_transport(&node, &t_tcp);
    RUPX_RUN(test_never_reached_never_advertises);
    RUPX_RUN(test_reached_advertises_until_lost);
    RUPX_RUN(test_private_peers_not_kept);
    node.map.state = RUPX_MAP_OFF;
    rupx_node_close(&node);
    snprintf(cmd, sizeof cmd, "rm -rf '%s'", dir);
    if (system(cmd) != 0) fprintf(stderr, "cleanup failed\n");
    return RUPX_TEST_RESULT();
}
