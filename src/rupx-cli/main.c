/* rupx-cli: talk to a local rupxd over its RPC socket.
 *   rupx-cli [-regtest|-testnet] [-datadir=DIR] [-rpc=SOCKET] <method> [args...]
 *   rupx-cli ... generate <n> <payout x-only pubkey hex> [threads] [--fast]   (CPU mining)
 *   rupx-cli ... wallet create|restore "<24 words>" [birth]|address|mineaddress|sync|balance|history|coins
 *             |savings|savingsaddress|tosavings <amount|all> [fee_rate]
 *   rupx-cli ... send <address> <amount RUPX> [fee_rate] [--from savings] [--offline] [--export=file[:path]|qr|sms]
 *   rupx-cli ... import <bundle.rupxb | "RUPX:..." text>   (submit an offline payment or chain bundle)
 *   rupx-cli ... explore [height|block hash|txid]       (a block explorer over this node: explore.c)
 *   rupx-cli ... exportchain <file.rupxb> [from] [to]      (the node's blocks as a chain bundle)
 *   rupx-cli ... wallet keyaddress                 (the key for arrangements; payments out of them)
 *   rupx-cli ... wallet depositaddress|deposits [--paid]   (§7.5: one address per customer or invoice)
 *   rupx-cli ... wallet restore "<24 words>" [birth] [--deposit-lookahead N]
 *   rupx-cli ... arrange|pst|swap ...              (joint, escrow, inheritance, swaps: arrange_cmd.c)
 * The wallet file is <datadir>/wallet.dat; its passphrase comes from RUPX_WALLET_PASSPHRASE or a prompt.
 * Prints the node's JSON reply. */
#define _POSIX_C_SOURCE 200809L
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#ifndef _WIN32
#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>
#endif

#include "mine.h"
#include "rupx/os.h"

static char rpc_path[600];
FILE *rupx_out;
const char *rupx_cli_passphrase;

/* Send ["arg0","arg1",...] to the node at rpc_path and return the reply (malloc'd) or NULL. */
char *rupx_rpc_call(const char *rpc_path, int argc, const char *const *argv) {
    struct sockaddr_un a;
    int fd, i;
    size_t cap = 1 << 16, len = 0;
    char *reply;
    if (strlen(rpc_path) >= sizeof a.sun_path) { /* would silently connect to a truncated path */
        fprintf(stderr, "rupx-cli: RPC socket path is %zu characters; this system allows %zu. Use a shorter -datadir.\n",
                strlen(rpc_path), sizeof a.sun_path - 1);
        return NULL;
    }
    rupx_os_net_init();
    if ((fd = socket(AF_UNIX, SOCK_STREAM, 0)) < 0) return NULL;
    memset(&a, 0, sizeof a);
    a.sun_family = AF_UNIX;
    snprintf(a.sun_path, sizeof a.sun_path, "%s", rpc_path);
    rupx_unix_path(a.sun_path);
    if (connect(fd, (struct sockaddr *)&a, sizeof a) != 0) {
        rupx_sock_close(fd);
        return NULL;
    }
    { /* ["arg0","arg1",...]\n: each byte at most twice, plus quotes, commas and brackets */
        size_t need = 3, n = 0, done = 0;
        char *req;
        const char *s;
        for (i = 0; i < argc; i++) need += 2 * strlen(argv[i]) + 3;
        if (!(req = malloc(need))) { rupx_sock_close(fd); return NULL; }
        req[n++] = '[';
        for (i = 0; i < argc; i++) {
            if (i) req[n++] = ',';
            req[n++] = '"';
            for (s = argv[i]; *s; s++) {
                if (*s == '"' || *s == '\\') req[n++] = '\\';
                req[n++] = *s;
            }
            req[n++] = '"';
        }
        req[n++] = ']';
        req[n++] = '\n';
        while (done < n) {
            ssize_t w = rupx_sock_write(fd, req + done, n - done);
            if (w <= 0) break;
            done += (size_t)w;
        }
        free(req);
        if (done < n) { rupx_sock_close(fd); return NULL; }
    }
    if (!(reply = malloc(cap))) { rupx_sock_close(fd); return NULL; }
    for (;;) {
        ssize_t r;
        if (len + 1 >= cap) {
            char *nr = realloc(reply, cap *= 2);
            if (!nr) break;
            reply = nr;
        }
        if ((r = rupx_sock_read(fd, reply + len, cap - len - 1)) <= 0) break;
        len += (size_t)r;
    }
    reply[len] = '\0';
    rupx_sock_close(fd);
    return reply;
}

char *rupx_cli_call(int argc, const char *const *argv) { return rupx_rpc_call(rpc_path, argc, argv); }

int rupx_cli_main(int argc, char **argv) {
    const char *net = "regtest";
    char datadir[512] = "";
    int i = 1;
    rpc_path[0] = '\0'; /* called more than once in one process by the mobile bridge */
    for (; i < argc && argv[i][0] == '-'; i++) {
        if (strcmp(argv[i], "-regtest") == 0) net = "regtest";
        else if (strcmp(argv[i], "-testnet") == 0) net = "testnet";
        else if (strncmp(argv[i], "-datadir=", 9) == 0) snprintf(datadir, sizeof datadir, "%s", argv[i] + 9);
        else if (strncmp(argv[i], "-rpc=", 5) == 0) snprintf(rpc_path, sizeof rpc_path, "%s", argv[i] + 5);
        else {
            fprintf(stderr, "unknown option: %s\n", argv[i]);
            return 2;
        }
    }
    if (i >= argc) {
        fprintf(stderr, "usage: rupx-cli [-regtest|-testnet] [-datadir=DIR] [-rpc=SOCKET] <method> [args...]\n"
                        "  wallet: create|restore|address|keyaddress|depositaddress|deposits|mineaddress|sync|balance|history|coins\n"
                        "          |savings|savingsaddress|tosavings <amount|all> [fee_rate]\n"
                        "  send <address> <amount RUPX> [fee_rate] [--from savings] [--offline [--export=...]]\n");
        return 2;
    }
    if (!rpc_path[0]) {
        if (!datadir[0]) {
            const char *home = getenv(RUPX_HOME_ENV);
            snprintf(datadir, sizeof datadir, "%s/.rupaya/%s", home ? home : ".", net);
        }
        snprintf(rpc_path, sizeof rpc_path, "%s/rpc.sock", datadir);
    }
    if (strcmp(argv[i], "wallet") == 0 || strcmp(argv[i], "send") == 0 || strcmp(argv[i], "arrange") == 0 ||
        strcmp(argv[i], "pst") == 0 || strcmp(argv[i], "swap") == 0) {
        char wpath[700];
        rupx_net n = strcmp(net, "testnet") == 0 ? RUPX_NET_TESTNET : RUPX_NET_REGTEST;
        if (!datadir[0]) {
            const char *home = getenv(RUPX_HOME_ENV);
            snprintf(datadir, sizeof datadir, "%s/.rupaya/%s", home ? home : ".", net);
        }
        snprintf(wpath, sizeof wpath, "%s/wallet.dat", datadir);
        if (strcmp(argv[i], "wallet") == 0) return rupx_cli_wallet(n, wpath, argc - i - 1, argv + i + 1);
        if (strcmp(argv[i], "send") == 0) return rupx_cli_send(n, wpath, argc - i - 1, argv + i + 1);
        return rupx_cli_arrange(n, wpath, argv[i], argc - i - 1, argv + i + 1);
    }
    if (strcmp(argv[i], "explore") == 0)
        return rupx_cli_explore(strcmp(net, "testnet") == 0 ? RUPX_NET_TESTNET : strcmp(net, "regtest") == 0 ? RUPX_NET_REGTEST : RUPX_NET_MAINNET, argc - i - 1, argv + i + 1);
    if (strcmp(argv[i], "exportchain") == 0)
        return rupx_cli_exportchain(strcmp(net, "testnet") == 0 ? RUPX_NET_TESTNET : RUPX_NET_REGTEST, argc - i - 1, argv + i + 1);
    if (strcmp(argv[i], "import") == 0)
        return rupx_cli_import(strcmp(net, "testnet") == 0 ? RUPX_NET_TESTNET : RUPX_NET_REGTEST, argc - i - 1, argv + i + 1);
    if (strcmp(argv[i], "generate") == 0) {
        unsigned threads = 1;
        int k, fast = 0;
        if (argc - i < 3) {
            fprintf(stderr, "usage: rupx-cli generate <n> <payout pubkey hex> [threads] [--fast]\n");
            return 2;
        }
        for (k = i + 3; k < argc; k++) {
            if (strcmp(argv[k], "--fast") == 0) fast = 1;
            else threads = (unsigned)strtoul(argv[k], NULL, 10);
        }
        return rupx_cli_generate_mt(atoi(argv[i + 1]), argv[i + 2], threads, fast);
    }
    {
        char *reply = rupx_cli_call(argc - i, (const char *const *)argv + i);
        if (!reply) {
            fprintf(stderr, "rupx-cli: cannot reach rupxd at %s\n", rpc_path);
            return 1;
        }
        fputs(reply, RUPX_OUT);
        i = strstr(reply, "\"error\"") != NULL;
        free(reply);
        return i;
    }
}
