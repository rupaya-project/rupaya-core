/* rupxd: the Rupaya node daemon.
 *   rupxd [-regtest|-testnet|-mainnet] [-datadir=DIR] [-listen=IP:PORT|-nolisten]
 *         [-connect=IP:PORT ...] [-rpc=SOCKET] [-filedir=DIR] [-qrdir=DIR] [-sms=DEVICE]
 * Defaults: regtest; datadir ~/.rupaya/<network>; listen 0.0.0.0:<network port>;
 * RPC socket <datadir>/rpc.sock (mode 0600). */
#define _POSIX_C_SOURCE 200809L
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>

#include "node.h"
#include "rupx/file.h"
#include "rupx/qr.h"
#include "smsgw.h"
#include "rupx/error.h"

static volatile sig_atomic_t interrupted;

static void on_signal(int sig) {
    (void)sig;
    interrupted = 1;
}

int main(int argc, char **argv) {
    static rupx_node node;
    static const char *const names[3] = {"mainnet", "testnet", "regtest"};
    rupx_net net = RUPX_NET_REGTEST;
    char datadir[512] = "", listen_buf[64] = "", rpc[600] = "", filedir[512] = "", qrdir[512] = "", smsdev[256] = "";
    static rupx_transport t_file = {&rupx_file_ops, NULL, 0}, t_qr = {&rupx_qr_ops, NULL, 0}, t_sms = {&rupx_smsgw_ops, NULL, 0};
    const char *connects[16], *listen = listen_buf;
    int n_connect = 0, i, nolisten = 0, err;
    struct sigaction sa;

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
        const char *home = getenv("HOME");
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
        struct { const char *val, *key; rupx_transport *t; } extra[3];
        int e;
        extra[0].val = filedir; extra[0].key = "dir"; extra[0].t = &t_file;
        extra[1].val = qrdir; extra[1].key = "dir"; extra[1].t = &t_qr;
        extra[2].val = smsdev; extra[2].key = "device"; extra[2].t = &t_sms;
        for (e = 0; e < 3; e++) {
            char cfg[700];
            if (!extra[e].val[0]) continue;
            snprintf(cfg, sizeof cfg, "net=%s;%s=%s", names[net], extra[e].key, extra[e].val);
            if (extra[e].t->ops->open(extra[e].t, cfg) != 0 || rupx_node_add_transport(&node, extra[e].t) < 0) {
                fprintf(stderr, "rupxd: cannot open %s transport (%s)\n", extra[e].t->ops->caps(extra[e].t).name, extra[e].val);
                return 1;
            }
        }
    }
    printf("rupxd %s: height %u, datadir %s, rpc %s%s%s\n", names[net], node.cs.tip_height, datadir, rpc,
           nolisten ? "" : ", listening on ", nolisten ? "" : listen);
    fflush(stdout);
    for (i = 0; i < n_connect; i++)
        if (rupx_node_connect(&node, connects[i]) != RUPX_OK) fprintf(stderr, "warning: cannot reach %s\n", connects[i]);

    memset(&sa, 0, sizeof sa);
    sa.sa_handler = on_signal;
    sigaction(SIGINT, &sa, NULL);
    sigaction(SIGTERM, &sa, NULL);
    signal(SIGPIPE, SIG_IGN);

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
