/* rupxd: the Rupaya node daemon.
 *   rupxd [-regtest|-testnet|-mainnet] [-datadir=DIR] [-listen=IP:PORT|-nolisten]
 *         [-connect=ADDR ...] [-rpc=SOCKET] [-filedir=DIR] [-qrdir=DIR] [-sms=DEVICE]
 *         [-proxy=IP:PORT] [-i2psam=IP:PORT] [-pt=EXE [-ptmethod=obfs4]] [-lan] [-bt]
 *         [-peerfile=FILE ...] [-externaladdr=ADDR] [-light] [-par=N] [-nosignals]
 *         [-natpmp=0|1] [-natgw=IP] [-natlifetime=SECONDS]
 * -connect takes any PEERS-format address (IPv4, .onion, .b32.i2p, "ip:port#bridge-args") and
 * dials it over the matching transport. -proxy is a Tor SOCKS5 port; -i2psam an I2P SAM bridge;
 * -pt a pluggable-transport client (obfs4proxy, lyrebird); -lan finds peers by UDP multicast;
 * -bt uses Bluetooth RFCOMM (Linux, BlueZ). -peerfile imports addresses (one per line, as
 * scanned from a QR code or shared by hand); -externaladdr is advertised to peers (e.g. our onion).
 * -light keeps headers only (every proof of work checked) and proves payments with Merkle proofs
 * from FULL peers: `verifytx <txid> <from height>` (a phone or other small device).
 * -par=N verifies header proof of work on N threads (default: every core; 1 = one at a time).
 * -natpmp asks the home router to open our listen port with PCP or NAT-PMP (natpmp.h); on by
 * default on the testnet and mainnet when listening on a non-loopback address, off on regtest.
 * -natgw names the router (found by itself on Linux and macOS; a phone app must pass it).
 * -natlifetime asks for a shorter mapping (120..7200 s, default 7200).
 * Defaults: regtest; datadir ~/.rupaya/<network>; listen 0.0.0.0:<network port>;
 * RPC socket <datadir>/rpc.sock (mode 0600). */
#define _POSIX_C_SOURCE 200809L
#define _DARWIN_C_SOURCE /* _SC_NPROCESSORS_ONLN */
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

#include "discovery.h"
#include "node.h"
#include "rupx/lan.h"
#include "rupx/tcp.h"
#include "rupx/file.h"
#include "rupx/qr.h"
#include "rupx/os.h"
#include "smsgw.h"
#include "rupx/error.h"

static volatile sig_atomic_t interrupted;

static void on_signal(int sig) {
    (void)sig;
    interrupted = 1;
}

int rupxd_main(int argc, char **argv) {
    static rupx_node node;
    static const char *const names[3] = {"mainnet", "testnet", "regtest"};
    rupx_net net = RUPX_NET_REGTEST;
    char datadir[512] = "", listen_buf[64] = "", rpc[600] = "", filedir[512] = "", qrdir[512] = "", smsdev[256] = "";
    char proxy[64] = "", sam[64] = "", pt[400] = "", ptmethod[32] = "obfs4", lan[4] = "", bt[4] = "", ext[RUPX_ADDR_MAX] = "";
    static rupx_transport t_file = {&rupx_file_ops, NULL, 0}, t_qr = {&rupx_qr_ops, NULL, 0}, t_sms = {&rupx_smsgw_ops, NULL, 0};
    static rupx_transport t_tor = {&rupx_tcp_ops, NULL, 0}, t_i2p = {&rupx_tcp_ops, NULL, 0}, t_pt = {&rupx_tcp_ops, NULL, 0},
                          t_lan = {&rupx_lan_ops, NULL, 0}, t_bt = {&rupx_tcp_ops, NULL, 0};
    const char *connects[16], *peerfiles[8], *listen = listen_buf;
    int n_connect = 0, n_peerfile = 0, i, nolisten = 0, err, light = 0, par = 0, nosignals = 0, natpmp = -1;
    char natgw[64] = "";
    long natlife = 0;
#ifndef _WIN32
    struct sigaction sa;
#endif

    for (i = 1; i < argc; i++) {
        const char *a = argv[i];
        if (strcmp(a, "-regtest") == 0) net = RUPX_NET_REGTEST;
        else if (strcmp(a, "-testnet") == 0) net = RUPX_NET_TESTNET;
        else if (strcmp(a, "-mainnet") == 0) net = RUPX_NET_MAINNET;
        else if (strncmp(a, "-datadir=", 9) == 0) snprintf(datadir, sizeof datadir, "%s", a + 9);
        else if (strncmp(a, "-listen=", 8) == 0) snprintf(listen_buf, sizeof listen_buf, "%s", a + 8);
        else if (strcmp(a, "-nolisten") == 0) nolisten = 1;
        else if (strncmp(a, "-connect=", 9) == 0 && n_connect < 16) connects[n_connect++] = a + 9;
        else if (strncmp(a, "-rpc=", 5) == 0) snprintf(rpc, sizeof rpc, "%s", a + 5);
        else if (strncmp(a, "-filedir=", 9) == 0) snprintf(filedir, sizeof filedir, "%s", a + 9);
        else if (strncmp(a, "-qrdir=", 7) == 0) snprintf(qrdir, sizeof qrdir, "%s", a + 7);
        else if (strncmp(a, "-sms=", 5) == 0) snprintf(smsdev, sizeof smsdev, "%s", a + 5);
        else if (strncmp(a, "-proxy=", 7) == 0) snprintf(proxy, sizeof proxy, "%s", a + 7);
        else if (strncmp(a, "-i2psam=", 8) == 0) snprintf(sam, sizeof sam, "%s", a + 8);
        else if (strncmp(a, "-pt=", 4) == 0) snprintf(pt, sizeof pt, "%s", a + 4);
        else if (strncmp(a, "-ptmethod=", 10) == 0) snprintf(ptmethod, sizeof ptmethod, "%s", a + 10);
        else if (strcmp(a, "-lan") == 0) snprintf(lan, sizeof lan, "1");
        else if (strcmp(a, "-bt") == 0) snprintf(bt, sizeof bt, "1");
        else if (strncmp(a, "-peerfile=", 10) == 0 && n_peerfile < 8) peerfiles[n_peerfile++] = a + 10;
        else if (strncmp(a, "-externaladdr=", 14) == 0) snprintf(ext, sizeof ext, "%s", a + 14);
        else if (strcmp(a, "-light") == 0) light = 1;
        else if (strcmp(a, "-nosignals") == 0) nosignals = 1; /* inside an app: Ctrl-C and SIGTERM stay the app's */
        else if (strncmp(a, "-natpmp=", 8) == 0) natpmp = strcmp(a + 8, "0") != 0;
        else if (strncmp(a, "-natgw=", 7) == 0) snprintf(natgw, sizeof natgw, "%s", a + 7);
        else if (strncmp(a, "-natlifetime=", 13) == 0) natlife = strtol(a + 13, NULL, 10);
        else if (strncmp(a, "-par=", 5) == 0) par = (int)strtol(a + 5, NULL, 10);
        else {
            fprintf(stderr, "unknown option: %s\n", a);
            return 2;
        }
    }
    if (net == RUPX_NET_MAINNET) {
        fprintf(stderr, "mainnet has not launched: its genesis block is created on launch day (task T134).\n");
        return 2;
    }
    if (!datadir[0]) {
        const char *home = getenv(RUPX_HOME_ENV);
        char base[480];
        snprintf(base, sizeof base, "%s/.rupaya", home ? home : ".");
        mkdir(base, 0700); /* rupx_cs_open creates the per-network directory inside it */
        snprintf(datadir, sizeof datadir, "%s/%s", base, names[net]);
    }
    if (!listen_buf[0]) snprintf(listen_buf, sizeof listen_buf, "0.0.0.0:%u", rupx_net_default_port(net));
    if (!rpc[0]) snprintf(rpc, sizeof rpc, "%s/rpc.sock", datadir);

    if ((err = rupx_node_open(&node, net, datadir, nolisten ? NULL : listen, rpc))) {
        fprintf(stderr, "rupxd: failed to start (%s)\n", rupx_err_name(err));
        return 1;
    }
    {
        /* Optional transports: each opens with "net=<net>;<key>=<val>" when its option was given. */
        struct { const char *val, *key; rupx_transport *t; } extra[8];
        char ptcfg[512];
        int e;
        if (snprintf(ptcfg, sizeof ptcfg, "%s;ptmethod=%s;ptstate=%s", pt, ptmethod, datadir) >= (int)sizeof ptcfg) {
            fprintf(stderr, "rupxd: -pt, -ptmethod and -datadir are too long together\n");
            return 1;
        }
        extra[0].val = filedir; extra[0].key = "dir"; extra[0].t = &t_file;
        extra[1].val = qrdir; extra[1].key = "dir"; extra[1].t = &t_qr;
        extra[2].val = smsdev; extra[2].key = "device"; extra[2].t = &t_sms;
        extra[3].val = proxy; extra[3].key = "proxy"; extra[3].t = &t_tor;
        extra[4].val = sam; extra[4].key = "sam"; extra[4].t = &t_i2p;
        extra[5].val = pt[0] ? ptcfg : ""; extra[5].key = "pt"; extra[5].t = &t_pt;
        extra[6].val = lan[0] ? "0.0.0.0:0" : ""; extra[6].key = "listen"; extra[6].t = &t_lan;
        extra[7].val = bt; extra[7].key = "bt"; extra[7].t = &t_bt;
        for (e = 0; e < 8; e++) {
            char cfg[700];
            if (!extra[e].val[0]) continue;
            snprintf(cfg, sizeof cfg, "net=%s;%s=%s", names[net], extra[e].key, extra[e].val);
            if (extra[e].t->ops->open(extra[e].t, cfg) != 0 || rupx_node_add_transport(&node, extra[e].t) < 0) {
                fprintf(stderr, "rupxd: cannot open the %s transport (%s)\n", extra[e].key, extra[e].val);
                return 1;
            }
        }
    }
    node.light = light;
    if (par <= 0) par = (int)sysconf(_SC_NPROCESSORS_ONLN);
    node.cs.verify_threads = par > 0 ? (unsigned)(par > 64 ? 64 : par) : 1;
    rupx_discovery_load_seeds(&node);
    for (i = 0; i < n_peerfile; i++)
        if (rupx_discovery_load_file(&node, peerfiles[i]) < 0) fprintf(stderr, "warning: cannot read %s\n", peerfiles[i]);
    if (ext[0]) rupx_discovery_add(&node, ext); /* advertised in PEERS, so others can find us */
    if (natpmp < 0) natpmp = net != RUPX_NET_REGTEST; /* a practice chain has no business on the router */
    if (natpmp && !nolisten && strncmp(listen, "127.", 4) != 0) {
        const char *colon = strrchr(listen, ':');
        long port = colon ? strtol(colon + 1, NULL, 10) : 0;
        if (port > 0 && port < 65536 && rupx_natpmp_start(&node.map, natgw, 0, (uint16_t)port, rupx_natpmp_now_ms()) == 0 &&
            natlife >= 120 && natlife <= RUPX_NATPMP_LIFETIME)
            node.map.lifetime = (uint32_t)natlife; /* a phone asks for less: a killed app's port closes sooner */
    }
    printf("rupxd %s: height %u, datadir %s, rpc %s%s%s\n", names[net], node.cs.tip_height, datadir, rpc,
           nolisten ? "" : ", listening on ", nolisten ? "" : listen);
    fflush(stdout);
    for (i = 0; i < n_connect; i++) {
        int t = rupx_discovery_transport_for(&node, connects[i]);
        rupx_discovery_add_connect(&node, connects[i]); /* dialed again if the link drops */
        if (t < 0 || rupx_node_connect_via(&node, (size_t)t, connects[i]) != RUPX_OK)
            fprintf(stderr, "warning: cannot reach %s%s\n", connects[i], t < 0 ? " (no transport for that address)" : "");
    }

#ifdef _WIN32
    if (!nosignals) { /* no sigaction on Windows; no SIGPIPE either (a closed socket only fails the send) */
        signal(SIGINT, on_signal);
        signal(SIGTERM, on_signal);
    }
#else
    memset(&sa, 0, sizeof sa);
    sa.sa_handler = on_signal;
    if (!nosignals) {
        sigaction(SIGINT, &sa, NULL);
        sigaction(SIGTERM, &sa, NULL);
    }
    signal(SIGPIPE, SIG_IGN);
#endif

    while (!interrupted && !node.stop) {
        if (rupx_node_step(&node) == 0) {
            struct timespec ts = {0, 2000000};
            nanosleep(&ts, NULL);
        }
    }
    printf("rupxd: shutting down at height %u\n", node.cs.tip_height);
    rupx_node_close(&node);
    return 0;
}
