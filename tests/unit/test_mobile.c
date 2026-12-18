/* The mobile bridge (src/rupx-mobile): rupx-cli's commands in-process, the node on a thread.
 * The 24 words restore the same wallet; a wrong passphrase opens nothing; a mined payment shows up. */
#define _POSIX_C_SOURCE 200809L
#define _DARWIN_C_SOURCE /* mkdtemp */
#include "json.h"
#include "rupx_mobile.h"
#include "rupx_test.h"

#include <stdlib.h>
#include <time.h>
#include <unistd.h>

static char work[256], node_dir[300], rpc[320], dir_a[300], dir_b[300];

static void nap(void) {
    struct timespec ts = {0, 100000000};
    nanosleep(&ts, NULL);
}

/* One command against wallet/node directory `dir`, talking to the test node. */
static char *call(const char *dir, const char *pass, const char *a0, const char *a1, const char *a2) {
    char d[320], r[340];
    const char *v[6];
    int n = 0;
    snprintf(d, sizeof d, "-datadir=%s", dir);
    snprintf(r, sizeof r, "-rpc=%s", rpc);
    v[n++] = "-regtest";
    v[n++] = d;
    v[n++] = r;
    v[n++] = a0;
    if (a1) v[n++] = a1;
    if (a2) v[n++] = a2;
    return rupx_call(n, v, pass);
}

/* send <to> <amount> [flag] from wallet `dir` (four arguments: more than call() takes). */
static char *send(const char *dir, const char *pass, const char *to, const char *amount, const char *flag) {
    char d[320], r[340];
    const char *v[7] = {"-regtest", d, r, "send", to, amount, flag};
    snprintf(d, sizeof d, "-datadir=%s", dir);
    snprintf(r, sizeof r, "-rpc=%s", rpc);
    return rupx_call(flag ? 7 : 6, v, pass);
}

static char *field(const char *json, const char *key) { return json ? rupx_json_str(json, key, NULL) : NULL; }

RUPX_TEST(test_words_restore_same_wallet_and_receive) {
    const char *node_args[3];
    char nd[320], *r, *words, *addr_a, *addr_b, *key;
    int i, up = 0, code = -1;
    snprintf(nd, sizeof nd, "-datadir=%s", node_dir);
    node_args[0] = "-regtest";
    node_args[1] = nd;
    node_args[2] = "-nolisten";
    RUPX_CHECK_EQ_INT(rupx_node_start(3, node_args), 0);
    RUPX_CHECK_EQ_INT(rupx_node_start(3, node_args), -1); /* one node per process */
    for (i = 0; i < 200 && !up; i++) {
        r = call(node_dir, NULL, "getinfo", NULL, NULL);
        up = r && strstr(r, "\"height\"") != NULL;
        free(r);
        if (!up) nap();
    }
    RUPX_CHECK(up);

    r = call(dir_a, "pass one", "wallet", "create", NULL);
    words = field(r, "words");
    free(r);
    RUPX_CHECK(words != NULL);
    if (!words) return;
    r = call(dir_a, "pass one", "wallet", "address", NULL);
    addr_a = field(r, "address");
    free(r);

    /* Must not break: the words alone give back the same wallet, under any passphrase. */
    r = call(dir_b, "pass two", "wallet", "restore", words);
    RUPX_CHECK(r && strstr(r, "\"restored\":true"));
    free(r);
    r = call(dir_b, "pass two", "wallet", "address", NULL);
    addr_b = field(r, "address");
    free(r);
    RUPX_CHECK(addr_a && addr_b && strcmp(addr_a, addr_b) == 0);

    /* One wrong word is refused, not turned into some other wallet. */
    {
        char bad[600], dir_c[320];
        char *sp = strchr(words, ' ');
        snprintf(bad, sizeof bad, "zzzz%s", sp ? sp : "");
        snprintf(dir_c, sizeof dir_c, "%s/c", work);
        r = call(dir_c, "p", "wallet", "restore", bad);
        RUPX_CHECK(r && strstr(r, "\"error\""));
        free(r);
        snprintf(dir_c, sizeof dir_c, "%s/c/wallet.dat", work);
        RUPX_CHECK(access(dir_c, F_OK) != 0); /* no wallet was written */
    }

    /* A restore never overwrites a wallet that is already there: the first one still opens. */
    r = call(dir_a, "other", "wallet", "restore", words);
    RUPX_CHECK(r && strstr(r, "\"error\":\"ALREADY_KNOWN\""));
    free(r);
    r = call(dir_a, "pass one", "wallet", "address", NULL);
    RUPX_CHECK(r && strstr(r, "\"address\""));
    free(r);

    /* A wrong passphrase opens nothing. */
    r = call(dir_a, "not the passphrase", "wallet", "address", NULL);
    RUPX_CHECK(r && strstr(r, "\"error\":\"BAD_PASSPHRASE\""));
    free(r);

    /* Mined coins reach the wallet through the bridge. */
    r = call(dir_a, "pass one", "wallet", "mineaddress", NULL);
    key = field(r, "mining_key");
    free(r);
    RUPX_CHECK(key != NULL);
    if (key) {
        r = call(node_dir, NULL, "generate", "2", key);
        free(r);
        r = call(dir_a, "pass one", "wallet", "balance", NULL);
        RUPX_CHECK(r && strstr(r, "\"height\":2,") && !strstr(r, "\"balance\":\"0.00000000\""));
        free(r);
    }

    /* The app's miner: finds blocks for the wallet's mining key, counts hashes, stops on request. */
    if (key) {
        uint64_t s[5] = {0};
        RUPX_CHECK_EQ_INT(rupx_mine_start(rpc, key, 2), 0);
        RUPX_CHECK_EQ_INT(rupx_mine_start(rpc, key, 2), -1); /* one miner at a time */
        for (i = 0; i < 600 && s[3] < 2; i++) {
            rupx_mine_status(s);
            nap();
        }
        RUPX_CHECK_EQ_INT((int)s[0], 1);
        RUPX_CHECK_EQ_INT((int)s[2], 2);
        RUPX_CHECK(s[3] >= 2 && s[1] >= s[3]);
        rupx_mine_stop();
        rupx_mine_status(s);
        RUPX_CHECK_EQ_INT((int)s[0], 0);
        RUPX_CHECK_EQ_INT((int)s[4], 0);
        r = call(node_dir, NULL, "getinfo", NULL, NULL);
        RUPX_CHECK(r && !strstr(r, "\"height\":2,")); /* the chain grew past the 2 generated blocks */
        free(r);
        RUPX_CHECK_EQ_INT(rupx_mine_start("/nonexistent/rpc.sock", key, 1), 0);
        for (i = 0; i < 50 && s[4] == 0; i++) {
            rupx_mine_status(s);
            nap();
        }
        RUPX_CHECK_EQ_INT((int)s[4], 1); /* no node: says so and keeps trying */
        rupx_mine_stop();
    }

    /* Send: a preview shows the fee and changes nothing; the payment then reaches the other wallet. */
    if (key) {
        char *before, *after, *to, dir_d[320];
        snprintf(dir_d, sizeof dir_d, "%s/d", work); /* someone else (b holds a's own words) */
        r = call(dir_d, "pass d", "wallet", "create", NULL);
        free(r);
        r = call(dir_d, "pass d", "wallet", "address", NULL);
        to = field(r, "address");
        free(r);
        RUPX_CHECK(to != NULL);
        r = call(node_dir, NULL, "generate", "181", key); /* the first rewards mature (180 blocks) */
        free(r);
        before = call(dir_a, "pass one", "wallet", "history", NULL);
        r = send(dir_a, "pass one", to, "1.5", "--preview");
        RUPX_CHECK(r && strstr(r, "\"amount\":\"1.50000000\"") && strstr(r, "\"fee\":\"") && strstr(r, "\"total\":\"") &&
                   !strstr(r, "\"txid\"") && !strstr(r, "\"error\""));
        free(r);
        after = call(dir_a, "pass one", "wallet", "history", NULL);
        RUPX_CHECK(before && after && strcmp(before, after) == 0); /* nothing recorded, nothing set aside */
        free(before);
        free(after);
        r = send(dir_a, "pass one", "not-an-address", "1", "--preview");
        RUPX_CHECK(r && strstr(r, "\"error\":\"BAD_ADDRESS\""));
        free(r);
        r = send(dir_a, "pass one", to, "1.5", NULL);
        RUPX_CHECK(r && strstr(r, "\"txid\"") && strstr(r, "\"state\":\"SEEN_BY_NETWORK\""));
        free(r);
        r = call(node_dir, NULL, "generate", "1", key);
        free(r);
        r = call(dir_d, "pass d", "wallet", "balance", NULL);
        RUPX_CHECK(r && strstr(r, "\"balance\":\"1.50000000\""));
        free(r);
        /* History says which block a payment is in, and what a sent one paid in fee. */
        r = call(dir_d, "pass d", "wallet", "history", NULL);
        RUPX_CHECK(r && strstr(r, "\"state\":\"CONFIRMED\"") && strstr(r, "\"height\":") && !strstr(r, "\"fee\""));
        free(r);
        r = call(dir_a, "pass one", "wallet", "history", NULL);
        RUPX_CHECK(r && strstr(r, "\"direction\":\"out\",\"fee\":\"0.0"));
        free(r);

        /* A node that restarts forgets waiting payments; the wallet offers its own again on sync. */
        {
            char *txid;
            const char *node_args[3];
            char nd[320];
            int up = 0, code = -1;
            r = send(dir_a, "pass one", to, "2", NULL);
            txid = field(r, "txid");
            free(r);
            RUPX_CHECK(txid != NULL);
            r = call(node_dir, NULL, "stop", NULL, NULL);
            free(r);
            for (i = 0; i < 100 && rupx_node_running(&code); i++) nap();
            snprintf(nd, sizeof nd, "-datadir=%s", node_dir);
            node_args[0] = "-regtest";
            node_args[1] = nd;
            node_args[2] = "-nolisten";
            RUPX_CHECK_EQ_INT(rupx_node_start(3, node_args), 0);
            for (i = 0; i < 200 && !up; i++) {
                r = call(node_dir, NULL, "getinfo", NULL, NULL);
                up = r && strstr(r, "\"height\"") != NULL;
                free(r);
                if (!up) nap();
            }
            r = call(node_dir, NULL, "getrawmempool", NULL, NULL);
            RUPX_CHECK(r && txid && !strstr(r, txid)); /* forgotten */
            free(r);
            r = call(dir_a, "pass one", "wallet", "sync", NULL);
            free(r);
            r = call(node_dir, NULL, "getrawmempool", NULL, NULL);
            RUPX_CHECK(r && txid && strstr(r, txid)); /* offered again */
            free(r);
            r = call(node_dir, NULL, "generate", "1", key);
            free(r);
            r = call(dir_d, "pass d", "wallet", "balance", NULL);
            RUPX_CHECK(r && strstr(r, "\"balance\":\"3.50000000\""));
            free(r);
            free(txid);
        }
        free(to);
    }

    /* A command that only fails on stderr still answers JSON. */
    {
        const char *v[3] = {"-regtest", "-rpc=/nonexistent/rpc.sock", "getinfo"};
        r = rupx_call(3, v, NULL);
        RUPX_CHECK(r && strstr(r, "{\"error\":\"FAILED\",\"exit\":1}"));
        free(r);
    }

    r = call(node_dir, NULL, "stop", NULL, NULL);
    free(r);
    for (i = 0; i < 100 && rupx_node_running(&code); i++) nap();
    RUPX_CHECK(!rupx_node_running(&code));
    RUPX_CHECK_EQ_INT(code, 0);
    free(words);
    free(addr_a);
    free(addr_b);
    free(key);
}

int main(void) {
    char cmd[400];
    snprintf(work, sizeof work, "%s/xm.XXXXXX", getenv("TMPDIR") ? getenv("TMPDIR") : "/tmp");
    if (!mkdtemp(work)) return 1;
    unsetenv("RUPX_WALLET_PASSPHRASE");
    snprintf(node_dir, sizeof node_dir, "%s/node", work);
    snprintf(rpc, sizeof rpc, "%s/node/rpc.sock", work);
    snprintf(dir_a, sizeof dir_a, "%s/a", work);
    snprintf(dir_b, sizeof dir_b, "%s/b", work);
    RUPX_RUN(test_words_restore_same_wallet_and_receive);
    snprintf(cmd, sizeof cmd, "rm -rf '%s'", work);
    if (system(cmd) != 0) fprintf(stderr, "could not remove %s\n", work);
    return RUPX_TEST_RESULT();
}
