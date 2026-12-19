/* T096: which transport an address is dialed over, peer-list import, the outbound dialer, and
 * liveness (ping, re-handshake a silent peer, then drop it). */
#define _POSIX_C_SOURCE 200809L
#include "discovery.h"
#include "rupx/envelope.h"
#include "rupx/error.h"
#include "rupx_test.h"

#include <stdlib.h>
#include <unistd.h>

static uint64_t clk = 1000000;
static uint64_t now_fn(void) { return clk; }

/* A live duplex transport that records what was sent and never delivers anything. */
typedef struct { const char *name; uint8_t last_type; int sends; } fake;
static rupx_transport_caps fake_caps(const rupx_transport *t) {
    rupx_transport_caps c = {((const fake *)t->impl)->name, RUPX_BW_HIGH, RUPX_DIR_DUPLEX, RUPX_LAT_LIVE, RUPX_MAX_PAYLOAD};
    return c;
}
static int fake_open(rupx_transport *t, const char *c) { (void)t; (void)c; return 0; }
static int fake_send(rupx_transport *t, const char *peer, const uint8_t *env, size_t len) {
    fake *f = t->impl;
    (void)peer; (void)len;
    f->last_type = env[4]; /* §6.1: magic(4), then the type byte */
    f->sends++;
    return 0;
}
static int fake_recv(rupx_transport *t, char *p, size_t pc, uint8_t *b, size_t c) { (void)t; (void)p; (void)pc; (void)b; (void)c; return 0; }
static void fake_close(rupx_transport *t) { (void)t; }
static const rupx_transport_ops fake_ops = {fake_caps, fake_open, fake_send, fake_recv, fake_close};

static char dir[256];
static rupx_node node;
static fake f_tcp = {"tcp", 0, 0}, f_tor = {"tor", 0, 0}, f_i2p = {"i2p", 0, 0}, f_pt = {"pt-obfs4", 0, 0};
static rupx_transport t_tcp = {&fake_ops, &f_tcp, 0}, t_tor = {&fake_ops, &f_tor, 0}, t_i2p = {&fake_ops, &f_i2p, 0},
                      t_pt = {&fake_ops, &f_pt, 0};

static uint8_t type_of_last(const fake *f) { return f->last_type; }

RUPX_TEST(test_transport_for) {
    RUPX_CHECK_EQ_INT(rupx_discovery_transport_for(&node, "203.0.113.7:7865"), 0);
    RUPX_CHECK_EQ_INT(rupx_discovery_transport_for(&node, "abcdefghijklmnopqrstuvwxyz234567abcdefghijklmnopqrstuvwx.onion:7865"), 1);
    RUPX_CHECK_EQ_INT(rupx_discovery_transport_for(&node, "5bgxowoy22bbmm2dsgwunjqm7powkq5oruajpt3eafvwisxp4d2a.b32.i2p"), 2);
    RUPX_CHECK_EQ_INT(rupx_discovery_transport_for(&node, "198.51.100.2:443#cert=x;iat-mode=0"), 3);
    RUPX_CHECK_EQ_INT(rupx_discovery_transport_for(&node, "seed.example.com:7865"), -1); /* would need DNS */
    RUPX_CHECK_EQ_INT(rupx_discovery_transport_for(&node, "00:11:22:33:44:55/3"), -1);    /* no Bluetooth here */
}

RUPX_TEST(test_load_file_and_dial) {
    char path[300];
    FILE *f;
    snprintf(path, sizeof path, "%s/peers.txt", dir);
    f = fopen(path, "w");
    fputs("# my village's nodes\n  203.0.113.7:7865   # the mosque\n\n198.51.100.9:7865\n203.0.113.7:7865\n", f);
    fclose(f);
    RUPX_CHECK_EQ_INT(rupx_discovery_load_file(&node, path), 2); /* duplicate and comments skipped */
    RUPX_CHECK_EQ_INT(rupx_discovery_load_file(&node, "/nonexistent/peers"), -1);
    clk += 10;
    rupx_discovery_step(&node);
    RUPX_CHECK_EQ_INT(node.n_peers, 2); /* both dialed over TCP with a VERSION each */
    RUPX_CHECK(rupx_node_peer(&node, 0, "203.0.113.7:7865", 0) && rupx_node_peer(&node, 0, "198.51.100.9:7865", 0));
    RUPX_CHECK_EQ_INT(f_tcp.sends, 2);
    rupx_discovery_step(&node); /* within the same 10 s: no further dialing */
    RUPX_CHECK_EQ_INT(f_tcp.sends, 2);
}

RUPX_TEST(test_liveness) {
    rupx_peer *p = rupx_node_peer(&node, 0, "203.0.113.7:7865", 0);
    size_t i;
    for (i = 0; i < node.n_peers; i++) node.peers[i].ready = 1; /* as if both answered VERSION */
    node.last_discovery = clk + 100000;                           /* keep the dialer out of this test */
    f_tcp.sends = 0;
    clk += RUPX_PING_SECONDS;
    rupx_discovery_step(&node);
    RUPX_CHECK_EQ_INT(f_tcp.sends, 2);
    RUPX_CHECK_EQ_INT(type_of_last(&f_tcp), RUPX_MSG_PING);
    /* One peer keeps talking; the other goes silent for 10 minutes and is re-handshaken. */
    clk += RUPX_SILENT_SECONDS - RUPX_PING_SECONDS;
    p = rupx_node_peer(&node, 0, "198.51.100.9:7865", 0);
    p->last_recv = p->last_ping = clk; /* and no ping due to it, so the last send is the VERSION */
    rupx_discovery_step(&node);
    p = rupx_node_peer(&node, 0, "203.0.113.7:7865", 0);
    RUPX_CHECK(p && !p->ready && p->rehandshake_at == clk);
    RUPX_CHECK_EQ_INT(type_of_last(&f_tcp), RUPX_MSG_VERSION);
    /* Still silent two minutes later: dropped. The talkative peer stays. */
    clk += RUPX_PING_SECONDS;
    rupx_node_peer(&node, 0, "198.51.100.9:7865", 0)->last_recv = clk;
    rupx_discovery_step(&node);
    RUPX_CHECK(rupx_node_peer(&node, 0, "203.0.113.7:7865", 0) == NULL);
    RUPX_CHECK(rupx_node_peer(&node, 0, "198.51.100.9:7865", 0) != NULL);
    RUPX_CHECK_EQ_INT(node.n_peers, 1);
}

/* A -connect peer that drops (Wi-Fi off, USB unplugged) is dialed again; it is never put in the
 * address list that PEERS messages share, so a private address stays private. */
RUPX_TEST(test_connect_redial) {
    size_t addrs = node.n_addrs;
    rupx_peer *p;
    RUPX_CHECK_EQ_INT(rupx_discovery_add_connect(&node, "127.0.0.1:27865"), 1);
    RUPX_CHECK_EQ_INT(rupx_discovery_add_connect(&node, "127.0.0.1:27865"), 0); /* once */
    RUPX_CHECK_EQ_INT((int)node.n_addrs, (int)addrs);
    node.last_discovery = 0;
    clk += 10;
    rupx_discovery_step(&node);
    p = rupx_node_peer(&node, 0, "127.0.0.1:27865", 0);
    RUPX_CHECK(p != NULL);
    if (!p) return;
    *p = node.peers[--node.n_peers]; /* dropped, as liveness does */
    rupx_discovery_step(&node);         /* within the same 10 s: not yet */
    RUPX_CHECK(rupx_node_peer(&node, 0, "127.0.0.1:27865", 0) == NULL);
    clk += 10;
    rupx_discovery_step(&node);
    RUPX_CHECK(rupx_node_peer(&node, 0, "127.0.0.1:27865", 0) != NULL);
    RUPX_CHECK_EQ_INT((int)node.n_addrs, (int)addrs);
}

int main(void) {
    char cmd[300];
    snprintf(dir, sizeof dir, "%s/rupx_disc_%d", getenv("TMPDIR") ? getenv("TMPDIR") : ".", (int)getpid());
    if (rupx_node_open_bare(&node, RUPX_NET_REGTEST, dir)) return 1;
    node.now = now_fn;
    rupx_node_add_transport(&node, &t_tcp);
    rupx_node_add_transport(&node, &t_tor);
    rupx_node_add_transport(&node, &t_i2p);
    rupx_node_add_transport(&node, &t_pt);
    RUPX_RUN(test_transport_for);
    RUPX_RUN(test_load_file_and_dial);
    RUPX_RUN(test_liveness);
    RUPX_RUN(test_connect_redial);
    rupx_node_close(&node);
    snprintf(cmd, sizeof cmd, "rm -rf '%s'", dir);
    if (system(cmd) != 0) fprintf(stderr, "cleanup failed\n");
    return RUPX_TEST_RESULT();
}
