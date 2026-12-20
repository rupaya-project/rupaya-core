/* `rupx-cli wallet ...` and `rupx-cli send ...` (T071). Output is one JSON object per line. */
#define _POSIX_C_SOURCE 200809L
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#ifndef _WIN32
#include <termios.h>
#include <unistd.h>
#endif

#include "cli.h"
#include "inherit.h"
#include "json.h"
#include "memzero.h"
#include "mine.h"
#include "paystate.h"
#include "rupx/offline.h"
#include "rupx/qr.h"
#include "rupx/error.h"
#include "rupx/tx.h"
#include "rupx/os.h"
#include "rupx/tx_validate.h"
#include "scan.h"
#include "send.h"
#include "wallet.h"

/* Passphrase from the caller (mobile bridge), RUPX_WALLET_PASSPHRASE, else the terminal with echo off. */
static int get_passphrase(char *out, size_t cap, int confirm) {
    const char *env = rupx_cli_passphrase ? rupx_cli_passphrase : getenv("RUPX_WALLET_PASSPHRASE");
#ifdef _WIN32
    (void)confirm;
    if (env) {
        snprintf(out, cap, "%s", env);
        return RUPX_OK;
    }
    fprintf(stderr, "rupx-cli: set RUPX_WALLET_PASSPHRASE (no passphrase prompt on Windows)\n");
    return RUPX_ERR_BAD_PASSPHRASE;
#else
    FILE *tty;
    struct termios old, quiet;
    int rounds, r;
    char again[256];
    if (env) {
        snprintf(out, cap, "%s", env);
        return RUPX_OK;
    }
    if (!(tty = fopen("/dev/tty", "r+"))) return RUPX_ERR_BAD_PASSPHRASE;
    tcgetattr(fileno(tty), &old);
    quiet = old;
    quiet.c_lflag &= (tcflag_t)~ECHO;
    for (rounds = 0; rounds < (confirm ? 2 : 1); rounds++) {
        char *dst = rounds ? again : out;
        size_t dcap = rounds ? sizeof again : cap;
        fputs(rounds ? "Repeat passphrase: " : "Wallet passphrase: ", tty);
        fflush(tty);
        tcsetattr(fileno(tty), TCSANOW, &quiet);
        r = fgets(dst, (int)dcap, tty) != NULL;
        tcsetattr(fileno(tty), TCSANOW, &old);
        fputc('\n', tty);
        if (!r) { fclose(tty); return RUPX_ERR_BAD_PASSPHRASE; }
        dst[strcspn(dst, "\n")] = '\0';
    }
    fclose(tty);
    if (confirm && strcmp(out, again) != 0) return RUPX_ERR_BAD_PASSPHRASE;
    memzero(again, sizeof again);
    return out[0] ? RUPX_OK : RUPX_ERR_BAD_PASSPHRASE;
#endif
}

/* "12.5" RUPX -> paisa, exactly (at most 8 decimals). */
static int parse_amount(const char *s, uint64_t *out) {
    uint64_t whole = 0, frac = 0;
    int digits = 0;
    const char *p = s;
    if (!*p) return 0;
    for (; *p >= '0' && *p <= '9'; p++) {
        if (whole > RUPX_MAX_SUPPLY / 100000000u) return 0;
        whole = whole * 10 + (uint64_t)(*p - '0');
    }
    if (*p == '.')
        for (p++; *p >= '0' && *p <= '9'; p++, digits++) {
            if (digits == 8) return 0;
            frac = frac * 10 + (uint64_t)(*p - '0');
        }
    if (*p) return 0;
    while (digits++ < 8) frac *= 10;
    *out = whole * 100000000u + frac;
    return *out > 0 && *out <= RUPX_MAX_SUPPLY;
}

static void print_rupx(const char *key, uint64_t paisa, const char *sep) {
    fprintf(RUPX_OUT, "\"%s\":\"%llu.%08llu\"%s", key, (unsigned long long)(paisa / 100000000u),
           (unsigned long long)(paisa % 100000000u), sep);
}

static int fail(int err) {
    if (err == RUPX_CLI_WATCH_ONLY)
        fprintf(RUPX_OUT, "{\"error\":\"WATCH_ONLY\",\"message\":\"this wallet is watch-only: it holds no keys and cannot sign; "
                          "approve the payment on the device that has the 24 words\"}\n");
    else
        fprintf(RUPX_OUT, "{\"error\":\"%s\"}\n", rupx_err_name(err));
    return 1;
}

/* Every signing command loads through here, so a watch-only (desktop) wallet never reaches signing code. */
static int load(rupx_wallet *w, const char *path, char *pass, size_t cap) {
    int err = get_passphrase(pass, cap, 0);
    if (err) return err;
    err = rupx_wallet_load(w, path, pass);
    return err == RUPX_ERR_BAD_CONFIG ? RUPX_CLI_WATCH_ONLY : err;
}


static int cmp_txid(const void *a, const void *b) { return memcmp(a, b, 32); }

static int fail_msg(int err, const char *msg) {
    fprintf(RUPX_OUT, "{\"error\":\"%s\",\"message\":\"%s\"}\n", rupx_err_name(err), msg);
    return 1;
}

static uint32_t node_height(void) {
    const char *argv[1] = {"getinfo"};
    char *r = rupx_cli_call(1, argv);
    uint64_t h = 0;
    if (r) rupx_json_uint(r, "height", &h);
    free(r);
    return (uint32_t)h;
}

/* Create every missing directory above `path`, owner-only (a wallet may be made before any node
 * has run on this machine, e.g. on an offline computer). Existing directories are left as they are. */
static void make_parents(const char *path) {
    char d[700];
    size_t i;
    snprintf(d, sizeof d, "%s", path);
    for (i = 1; d[i]; i++)
        if (d[i] == '/') {
            d[i] = 0;
            mkdir(d, 0700);
            d[i] = '/';
        }
}

static int create_or_restore(rupx_net net, const char *path, const char *phrase, uint32_t birth, uint32_t deposits) {
    rupx_wallet w;
    char pass[256], words[512];
    uint8_t ent[32];
    int err;
    if (access(path, F_OK) == 0) return fail(RUPX_ERR_ALREADY_KNOWN); /* never overwrite a wallet */
    make_parents(path);
    if (phrase) {
        rupx_wallet_keys k;
        if ((err = rupx_keys_from_mnemonic(phrase, &k))) return fail(err);
        memcpy(ent, k.entropy, 32);
        rupx_keys_wipe(&k);
    } else {
        if (rupx_os_random(ent, 32)) return fail(RUPX_ERR_IO);
        birth = node_height() + 1; /* nothing before now can pay a brand-new wallet */
    }
    if ((err = get_passphrase(pass, sizeof pass, 1)) || (err = rupx_wallet_init(&w, net, ent, birth)))
        return fail(err);
    w.deposit_next = deposits; /* §7.5: watch every deposit key the operator says was handed out */
    if ((err = rupx_wallet_save(&w, path, pass)))
        return fail(err);
    if (!phrase) {
        rupx_keys_mnemonic(ent, words, sizeof words);
        fprintf(RUPX_OUT, "{\"words\":\"%s\",\"birth_height\":%u,\"note\":\"write these 24 words down; they are the only backup\"}\n",
               words, birth);
        memzero(words, sizeof words);
    } else {
        fprintf(RUPX_OUT, "{\"restored\":true,\"birth_height\":%u}\n", birth);
    }
    memzero(ent, sizeof ent);
    memzero(pass, sizeof pass);
    rupx_wallet_free(&w);
    return 0;
}

/* `wallet watch <code>`: the desktop's wallet from the phone's pairing code
 * rupxwatch1:<network>:<birth height>:<next key>:<hex savings public keys 0..n-1>[:<hex mining public key>].
 * No seed, no secret: the desktop can mine to the phone's mining key, never spend from it. */
static int watch_create(rupx_net net, const char *path, const char *code) {
    static const char *const names[] = {"mainnet", "testnet", "regtest"};
    rupx_wallet w;
    char pass[256], prefix[40];
    const char *hex;
    unsigned long birth, next;
    size_t plen, n, hlen;
    const char *mine;
    uint8_t none[32] = {0}, mining_x[32] = {0};
    int err, pos = 0;
    if (access(path, F_OK) == 0) return fail(RUPX_ERR_ALREADY_KNOWN); /* never overwrite a wallet */
    plen = (size_t)snprintf(prefix, sizeof prefix, "rupxwatch1:%s:", names[net]);
    if (strncmp(code, prefix, plen) != 0) return fail_msg(RUPX_ERR_BAD_CONFIG, "not a pairing code for this network");
    if (sscanf(code + plen, "%lu:%lu:%n", &birth, &next, &pos) != 2 || pos == 0) return fail(RUPX_ERR_BAD_CONFIG);
    hex = code + plen + pos;
    mine = strchr(hex, ':');
    hlen = mine ? (size_t)(mine - hex) : strlen(hex);
    n = hlen / 64;
    if (n == 0 || n > 1024 || hlen != n * 64 || next > n || birth > 0xffffffffUL) return fail(RUPX_ERR_BAD_CONFIG);
    if (mine && (strlen(mine + 1) != 64 || rupx_unhex(mine + 1, mining_x, 32) != 32)) return fail(RUPX_ERR_BAD_CONFIG);
    make_parents(path);
    if ((err = rupx_wallet_init(&w, net, none, (uint32_t)birth))) return fail(err);
    rupx_keys_wipe(&w.keys);
    w.watch_only = 1;
    memcpy(w.keys.mining_x, mining_x, 32);
    if (!(w.pq_pk = malloc(n * 32))) { rupx_wallet_free(&w); return fail(RUPX_ERR_IO); }
    {
        char *keys = malloc(hlen + 1); /* the savings keys, without the mining key after them */
        long got = -1;
        if (keys) { memcpy(keys, hex, hlen); keys[hlen] = 0; got = rupx_unhex(keys, w.pq_pk[0], n * 32); }
        free(keys);
        if (got != (long)(n * 32)) { rupx_wallet_free(&w); return fail(RUPX_ERR_BAD_CONFIG); }
    }
    w.n_pq = (uint32_t)n;
    w.pq_next = (uint32_t)next;
    if ((err = get_passphrase(pass, sizeof pass, 1)) || (err = rupx_wallet_save(&w, path, pass))) {
        memzero(pass, sizeof pass);
        rupx_wallet_free(&w);
        return fail(err);
    }
    memzero(pass, sizeof pass);
    fprintf(RUPX_OUT, "{\"watch_only\":true,\"keys\":%zu,\"birth_height\":%lu}\n", n, birth);
    rupx_wallet_free(&w);
    return 0;
}

int rupx_cli_wallet(rupx_net net, const char *path, int argc, char **argv) {
    rupx_wallet w;
    char pass[256];
    uint32_t tip = 0;
    size_t i;
    int err;
    const char *cmd = argc > 0 ? argv[0] : "";

    if (strcmp(cmd, "create") == 0) return create_or_restore(net, path, NULL, 0, 0);
    if (strcmp(cmd, "restore") == 0) { /* restore "<24 words>" [birth] [--deposit-lookahead N] */
        unsigned long birth = 0, deposits = 0;
        int k;
        char *end;
        if (argc < 2) return fail(RUPX_ERR_BAD_MNEMONIC);
        for (k = 2; k < argc; k++) {
            int la = strcmp(argv[k], "--deposit-lookahead") == 0;
            const char *v = la ? (k + 1 < argc ? argv[++k] : "") : argv[k];
            unsigned long n = strtoul(v, &end, 10);
            if (!*v || *end || (la ? n >= RUPX_DEPOSIT_MAX : n > 0xffffffffUL)) return fail(RUPX_ERR_BAD_CONFIG);
            if (la) deposits = n;
            else birth = n;
        }
        return create_or_restore(net, path, argv[1], (uint32_t)birth, (uint32_t)deposits);
    }
    if (strcmp(cmd, "watch") == 0) return argc < 2 ? fail(RUPX_ERR_BAD_CONFIG) : watch_create(net, path, argv[1]);
    if ((err = get_passphrase(pass, sizeof pass, 0)) || (err = rupx_wallet_load_watch(&w, path, pass))) return fail(err);
    if (w.net != net) { rupx_wallet_free(&w); return fail(RUPX_ERR_BAD_CONFIG); }
    static const uint8_t no_key[32];
    int can_mine = w.watch_only && strcmp(cmd, "mineaddress") == 0 && memcmp(w.keys.mining_x, no_key, 32) != 0;
    if (w.watch_only && !can_mine && strcmp(cmd, "sync") != 0 && strcmp(cmd, "balance") != 0 && strcmp(cmd, "savings") != 0 &&
        strcmp(cmd, "savingsaddress") != 0 && strcmp(cmd, "history") != 0 && strcmp(cmd, "coins") != 0) {
        memzero(pass, sizeof pass);
        rupx_wallet_free(&w);
        return fail(RUPX_CLI_WATCH_ONLY); /* everything else signs or shows a pocket key it does not have */
    }

    if (strcmp(cmd, "address") == 0 || strcmp(cmd, "mineaddress") == 0 || strcmp(cmd, "keyaddress") == 0) {
        char addr[RUPX_ADDRESS_MAX], hex[65];
        if (cmd[0] == 'k') { /* §7.4: for arrangements, and for payments out of them */
            rupx_keyaddr_encode(net, w.keys.arrange_x, addr, sizeof addr);
            rupx_tohex(w.keys.arrange_x, 32, hex);
            fprintf(RUPX_OUT, "{\"key\":\"%s\",\"address\":\"%s\"}\n", hex, addr);
        } else if (cmd[0] == 'a') {
            rupx_address_encode(net, w.keys.B_scan, w.keys.B_spend, addr, sizeof addr);
            fprintf(RUPX_OUT, "{\"address\":\"%s\"}\n", addr);
        } else {
            rupx_tohex(w.keys.mining_x, 32, hex);
            fprintf(RUPX_OUT, "{\"mining_key\":\"%s\"}\n", hex);
        }
        rupx_wallet_free(&w);
        return 0;
    }

    if ((err = rupx_wallet_sync(&w, rupx_cli_call, &tip))) {
        rupx_wallet_free(&w);
        return fail(err);
    }
    rupx_inherit_warn(&w, tip, stderr);
    if (strcmp(cmd, "savingsaddress") == 0) { /* after the sync: the gap limit needs the highest paid key */
        char addr[RUPX_ADDRESS_MAX], hex[65];
        uint32_t i0 = w.pq_next;
        if (w.watch_only && i0 >= w.n_pq) {
            memzero(pass, sizeof pass);
            rupx_wallet_free(&w);
            return fail_msg(RUPX_ERR_RANGE, "every savings key from the phone is handed out; pair again to get more");
        }
        if (i0 != rupx_wallet_pq_issue_index(&w)) {
            memzero(pass, sizeof pass);
            rupx_wallet_free(&w);
            return fail_msg(RUPX_ERR_RANGE, "20 savings addresses are waiting for their first payment; use one of them or wait until one is paid");
        }
        if ((err = rupx_wallet_pq_extend(&w, i0 + 1))) { rupx_wallet_free(&w); return fail(err); } /* cache covers pq_next */
        rupx_pqaddr_encode(net, w.pq_pk[i0], addr, sizeof addr);
        rupx_tohex(w.pq_pk[i0], 32, hex);
        w.pq_next = i0 + 1;
        err = rupx_wallet_save(&w, path, pass);
        if (!err) fprintf(RUPX_OUT, "{\"key\":\"%s\",\"address\":\"%s\"}\n", hex, addr);
        memzero(pass, sizeof pass);
        rupx_wallet_free(&w);
        return err ? fail(err) : 0;
    }
    if (strcmp(cmd, "depositaddress") == 0) { /* §7.5, after the sync: never hand out a paid key */
        char addr[RUPX_ADDRESS_MAX], hex[65];
        uint8_t x[32];
        uint32_t i0;
        int beyond = 0;
        if (!(err = rupx_wallet_deposit_issue(&w, &i0, x, &beyond)) && !(err = rupx_wallet_save(&w, path, pass))) {
            rupx_keyaddr_encode(net, x, addr, sizeof addr);
            rupx_tohex(x, 32, hex);
            fprintf(RUPX_OUT, "{\"address\":\"%s\",\"key\":\"%s\",\"index\":%u,\"beyond_lookahead\":%s}\n", addr, hex, i0,
                    beyond ? "true" : "false");
            if (beyond)
                fprintf(stderr, "note: more than %u unpaid deposit addresses in a row; to restore this wallet, pass "
                                "--deposit-lookahead %u or more\n", RUPX_DEPOSIT_LOOKAHEAD, i0 + 1);
        }
        memzero(pass, sizeof pass);
        rupx_wallet_free(&w);
        return err ? fail(err) : 0;
    }
    if (strcmp(cmd, "savingskeys") == 0) { /* the pairing code for the desktop: public savings keys only */
        static const char *const names[] = {"mainnet", "testnet", "regtest"};
        uint32_t n = w.pq_used + 2 * RUPX_PQ_GAP, k;
        char hex[65];
        if (argc > 1) n = (uint32_t)strtoul(argv[1], NULL, 10);
        if (n < w.pq_next) n = w.pq_next; /* every key already handed out, so the desktop sees its payments */
        if (n == 0 || n > 1024) { rupx_wallet_free(&w); return fail(RUPX_ERR_RANGE); }
        if ((err = rupx_wallet_pq_extend(&w, n))) { rupx_wallet_free(&w); return fail(err); }
        fprintf(RUPX_OUT, "{\"pairing\":\"rupxwatch1:%s:%u:%u:", names[w.net], w.birth_height, w.pq_next);
        for (k = 0; k < n; k++) { rupx_tohex(w.pq_pk[k], 32, hex); fputs(hex, RUPX_OUT); }
        if (!w.watch_only) { rupx_tohex(w.keys.mining_x, 32, hex); fprintf(RUPX_OUT, ":%s", hex); } /* mine to the phone */
        fprintf(RUPX_OUT, "\",\"keys\":%u,\"next\":%u}\n", n, w.pq_next);
        err = rupx_wallet_save(&w, path, pass); /* the derived keys are cached */
        memzero(pass, sizeof pass);
        rupx_wallet_free(&w);
        return err ? fail(err) : 0;
    }
    if (strcmp(cmd, "sync") == 0 || strcmp(cmd, "balance") == 0 || strcmp(cmd, "savings") == 0) {
        int sv = strcmp(cmd, "savings") == 0;
        uint64_t spendable, pending, total = rupx_wallet_balance(&w, tip, sv, &spendable, &pending);
        fprintf(RUPX_OUT, "{\"height\":%u,", tip);
        print_rupx(sv ? "savings" : "balance", total, ",");
        print_rupx("spendable", spendable, ",");
        print_rupx("pending_out", pending, "}\n");
    } else if (strcmp(cmd, "tosavings") == 0) { /* spending pocket -> a fresh savings address */
        rupx_recipient to;
        const uint8_t *raw;
        size_t raw_len;
        uint8_t txid[32];
        uint64_t fee, rate = argc > 2 ? strtoull(argv[2], NULL, 10) : RUPX_DEFAULT_FEERATE, spendable, pending, nin = 0;
        uint32_t i0 = rupx_wallet_pq_issue_index(&w); /* at the gap limit, an unpaid key again: never blocked */
        char txhex[65];
        if (argc < 2) { rupx_wallet_free(&w); return fail(RUPX_ERR_AMOUNT_RANGE); }
        if (strcmp(argv[1], "all") == 0) { /* what one send carries: the largest RUPX_MAX_SEND_INPUTS coins minus the fee */
            uint64_t sum = 0;
            size_t left = 0, take;
            char *used = calloc(w.n_coins ? w.n_coins : 1, 1);
            if (!used) { rupx_wallet_free(&w); return fail(RUPX_ERR_IO); }
            for (take = 0; take < RUPX_MAX_SEND_INPUTS; take++) {
                size_t best = w.n_coins;
                for (i = 0; i < w.n_coins; i++) {
                    const rupx_wcoin *c = &w.coins[i];
                    if (used[i] || c->kind == RUPX_COIN_SCRIPT || c->kind == RUPX_COIN_PQ || c->state != RUPX_COIN_UNSPENT ||
                        (c->is_coinbase && (uint64_t)c->height + RUPX_COINBASE_MATURITY > (uint64_t)tip + 1))
                        continue; /* same eligibility as the selection in rupx_wallet_send */
                    if (best == w.n_coins || c->amount > w.coins[best].amount) best = i;
                }
                if (best == w.n_coins) break;
                used[best] = 1;
                sum += w.coins[best].amount;
                nin++;
            }
            free(used);
            rupx_wallet_balance(&w, tip, RUPX_POCKET_SPENDING, &spendable, &pending);
            left = spendable > sum;
            fee = rate * rupx_send_size_bound(nin, 0, 2);
            to.amount = sum > fee ? sum - fee : 0;
            if (left) fprintf(stderr, "rupx-cli: more than %d coins: moving the largest %llu now; run tosavings all again for the rest\n",
                              RUPX_MAX_SEND_INPUTS, (unsigned long long)nin);
        } else if (!parse_amount(argv[1], &to.amount)) {
            rupx_wallet_free(&w);
            return fail(RUPX_ERR_AMOUNT_RANGE);
        }
        if (to.amount == 0) { rupx_wallet_free(&w); return fail(RUPX_ERR_INSUFFICIENT_FUNDS); }
        if ((err = rupx_wallet_pq_extend(&w, i0 + 1))) { rupx_wallet_free(&w); return fail(err); }
        memset(&to.dest, 0, sizeof to.dest);
        to.dest.kind = RUPX_DEST_PQ;
        memcpy(to.dest.payload, w.pq_pk[i0], 32);
        if ((err = rupx_wallet_send(&w, &to, 1, rate, tip, &raw, &raw_len, txid, &fee, RUPX_POCKET_SPENDING))) {
            rupx_wallet_free(&w);
            return fail(err);
        }
        if (i0 == w.pq_next) w.pq_next = i0 + 1; /* the key is paid now; the scanner sets pq_used when it confirms */
        if (!rupx_cli_broadcast(raw, raw_len)) { rupx_wallet_free(&w); return 1; } /* nothing saved: coins stay free */
        rupx_pay_seen(rupx_wallet_find_hist(&w, txid));
        rupx_tohex(txid, 32, txhex);
        fprintf(RUPX_OUT, "{\"txid\":\"%s\",\"state\":\"%s\",\"size\":%zu,", txhex,
               rupx_pay_state_name(rupx_wallet_find_hist(&w, txid)->state), raw_len);
        print_rupx("fee", fee, "}\n");
    } else if (strcmp(cmd, "history") == 0) {
        /* "mined": a block reward of ours (a coinbase coin), so the app can say "block found"
         * instead of "coins received". Coinbase txids sorted once, then looked up. */
        size_t nmined = 0;
        uint8_t (*mined)[32] = malloc((w.n_coins ? w.n_coins : 1) * sizeof *mined);
        if (!mined) { rupx_wallet_free(&w); return fail(RUPX_ERR_IO); }
        for (i = 0; i < w.n_coins; i++)
            if (w.coins[i].is_coinbase) memcpy(mined[nmined++], w.coins[i].txid, 32);
        qsort(mined, nmined, 32, cmp_txid);
        for (i = 0; i < w.n_hist; i++) {
            char hex[65];
            const rupx_whist *h = &w.hist[i];
            uint64_t mag = h->delta < 0 ? (uint64_t)(-h->delta) : (uint64_t)h->delta;
            rupx_tohex(h->txid, 32, hex);
            fprintf(RUPX_OUT, "{\"txid\":\"%s\",\"state\":\"%s\",\"confirmations\":%u,\"direction\":\"%s\",", hex,
                   rupx_pay_state_name(h->state), rupx_pay_confirmations(h, tip), h->outgoing ? "out" : "in");
            if (!h->outgoing && bsearch(h->txid, mined, nmined, 32, cmp_txid)) fprintf(RUPX_OUT, "\"mined\":true,");
            if (h->outgoing) print_rupx("fee", h->fee, ",");
            if (h->state == RUPX_PAY_CONFIRMED) fprintf(RUPX_OUT, "\"height\":%u,", h->height);
            print_rupx("amount", mag, "}\n");
        }
        free(mined);
    } else if (strcmp(cmd, "deposits") == 0) { /* every deposit address handed out; --paid: only those paid */
        int paid_only = argc > 1 && strcmp(argv[1], "--paid") == 0;
        uint32_t k;
        fprintf(RUPX_OUT, "{\"next\":%u,\"used\":%u}\n", w.deposit_next, w.deposit_used);
        for (k = 0; k < w.deposit_next; k++) {
            char addr[RUPX_ADDRESS_MAX];
            uint8_t x[32];
            uint64_t got = 0;
            size_t n = 0;
            if ((err = rupx_wallet_deposit_key(&w, k, x))) break;
            for (i = 0; i < w.n_coins; i++) {
                const rupx_wcoin *c = &w.coins[i];
                if (c->kind == RUPX_COIN_DEPOSIT && memcmp(c->x, x, 32) == 0) { got += c->amount; n++; }
            }
            if (paid_only && !n) continue;
            rupx_keyaddr_encode(net, x, addr, sizeof addr);
            fprintf(RUPX_OUT, "{\"index\":%u,\"address\":\"%s\",\"payments\":%zu,", k, addr, n);
            print_rupx("received", got, "}\n");
        }
        if (err) { rupx_wallet_free(&w); return fail(err); }
    } else if (strcmp(cmd, "coins") == 0) {
        for (i = 0; i < w.n_coins; i++) {
            char tx[65], x[65];
            const rupx_wcoin *c = &w.coins[i];
            static const char *const kinds[] = {"silent", "mining", "arrangement", "key", "savings", "swap", "deposit", "unknown"};
            if (c->state == RUPX_COIN_SPENT) continue;
            rupx_tohex(c->txid, 32, tx);
            rupx_tohex(c->x, 32, x);
            fprintf(RUPX_OUT, "{\"outpoint\":\"%s:%u\",\"key\":\"%s\",\"height\":%u,\"kind\":\"%s\",\"state\":\"%s\",", tx, c->index, x,
                   c->height, kinds[c->kind < 7 ? c->kind : 7], c->state ? "pending" : "unspent");
            print_rupx("amount", c->amount, "}\n");
        }
    } else {
        rupx_wallet_free(&w);
        return fail(RUPX_ERR_BAD_CONFIG);
    }
    err = rupx_wallet_save(&w, path, pass);
    memzero(pass, sizeof pass);
    rupx_wallet_free(&w);
    return err ? fail(err) : 0;
}

/* Hand a signed transaction over without a network (US3): a .rupxb file, a QR code, or SMS text. */
static void export_offline(rupx_net net, const uint8_t *raw, size_t raw_len, const char *txhex, const char *how) {
    uint8_t env[RUPX_MAX_TX_SIZE + 32];
    rupx_writer w;
    rupx_writer_init(&w, env, sizeof env);
    rupx_envelope_encode(&w, net, RUPX_MSG_TX, raw, raw_len);
    if (strncmp(how, "file", 4) == 0) {
        char path[600];
        const uint8_t *e[1];
        size_t len = w.len;
        e[0] = env;
        if (how[4] == ':') snprintf(path, sizeof path, "%s", how + 5);
        else snprintf(path, sizeof path, "%.16s.rupxb", txhex);
        if (rupx_bundle_write(path, net, e, &len, 1) == RUPX_OK) fprintf(RUPX_OUT, "{\"exported\":\"file\",\"path\":\"%s\"}\n", path);
        else fail(RUPX_ERR_IO);
    } else {
        char text[4096], svg[600];
        int version = 0;
        if (rupx_text_encode(env, w.len, text, sizeof text)) { fail(RUPX_ERR_TOO_LONG); return; }
        if (strcmp(how, "qr") == 0) {
            snprintf(svg, sizeof svg, "%.16s.svg", txhex);
            if (rupx_qr_print(text, stderr, &version) == RUPX_OK) rupx_qr_svg(text, svg, &version);
            fprintf(RUPX_OUT, "{\"exported\":\"qr\",\"qr_version\":%d,\"svg\":\"%s\",\"text\":\"%s\"}\n", version, svg, text);
        } else { /* sms: text a gateway number; long texts are split and rejoined automatically */
            fprintf(RUPX_OUT, "{\"exported\":\"sms\",\"parts\":%zu,\"text\":\"%s\"}\n", (strlen(text) + 152) / 153, text);
        }
    }
}

/* import <bundle.rupxb | RUPX:text>: submit what it carries to the local node. Transactions print
 * the node's reply each; blocks (a chain bundle can hold thousands) are counted. */
typedef struct {
    rupx_net net;
    unsigned long blocks_ok, blocks_bad; /* the node accepts a block it already has: re-imports are harmless */
} import_ctx;

static void submit_env(void *ctx, const uint8_t *env, size_t len) {
    import_ctx *c = ctx;
    uint8_t type;
    const uint8_t *pl;
    size_t plen, used;
    char *hex, *reply;
    const char *a[2];
    if (rupx_envelope_decode(c->net, env, len, &type, &pl, &plen, &used) || (type != RUPX_MSG_TX && type != RUPX_MSG_BLOCK)) return;
    if (!(hex = malloc(2 * plen + 1))) return;
    rupx_tohex(pl, plen, hex);
    a[0] = type == RUPX_MSG_TX ? "sendrawtransaction" : "submitblock";
    a[1] = hex;
    reply = rupx_cli_call(2, a);
    if (type == RUPX_MSG_TX) fprintf(RUPX_OUT, "%s", reply ? reply : "{\"error\":\"IO\"}\n");
    else if (reply && !strstr(reply, "\"error\"")) c->blocks_ok++;
    else c->blocks_bad++;
    free(reply);
    free(hex);
}

int rupx_cli_import(rupx_net net, int argc, char **argv) {
    import_ctx c;
    memset(&c, 0, sizeof c);
    c.net = net;
    if (argc < 1) return fail(RUPX_ERR_BAD_CONFIG);
    if (strncmp(argv[0], RUPX_TEXT_PREFIX, strlen(RUPX_TEXT_PREFIX)) == 0) {
        uint8_t env[RUPX_MAX_TX_SIZE + 32];
        long n = rupx_text_decode(argv[0], env, sizeof env);
        if (n <= 0) return fail(RUPX_ERR_BAD_CHECKSUM);
        submit_env(&c, env, (size_t)n);
    } else {
        long n = rupx_bundle_read(argv[0], net, submit_env, &c);
        if (n < 0) return fail((int)-n);
    }
    if (c.blocks_ok || c.blocks_bad)
        fprintf(RUPX_OUT, "{\"blocks_accepted\":%lu,\"blocks_rejected\":%lu}\n", c.blocks_ok, c.blocks_bad);
    return c.blocks_bad ? 1 : 0;
}

/* exportchain <file> [from height] [to height]: the node's blocks as a .rupxb chain bundle (FR-032),
 * so a chain can travel by USB stick, torrent or IPFS and be loaded with `import`. */
int rupx_cli_exportchain(rupx_net net, int argc, char **argv) {
    rupx_bundle_writer w;
    uint64_t tip, h, from = argc > 1 ? strtoull(argv[1], NULL, 10) : 1, to;
    unsigned long n = 0;
    const char *a[2];
    char *reply, num[24];
    if (argc < 1) return fail(RUPX_ERR_BAD_CONFIG);
    a[0] = "getinfo";
    if (!(reply = rupx_cli_call(1, a)) || !rupx_json_uint(reply, "height", &tip)) { free(reply); return fail(RUPX_ERR_IO); }
    free(reply);
    to = argc > 2 ? strtoull(argv[2], NULL, 10) : tip;
    if (from < 1 || to > tip || from > to) return fail(RUPX_ERR_RANGE);
    if (rupx_bundle_begin(&w, argv[0], net) != RUPX_OK) return fail(RUPX_ERR_IO);
    for (h = from; h <= to && w.ok; h++) {
        char *hash = NULL, *hex = NULL;
        uint8_t *blk = NULL, *env = NULL;
        long blen;
        snprintf(num, sizeof num, "%llu", (unsigned long long)h);
        a[0] = "getblockhash";
        a[1] = num;
        reply = rupx_cli_call(2, a);
        hash = reply ? rupx_json_str(reply, "result", NULL) : NULL;
        free(reply);
        a[0] = "getblock";
        a[1] = hash ? hash : "";
        reply = hash ? rupx_cli_call(2, a) : NULL;
        hex = reply ? rupx_json_str(reply, "result", NULL) : NULL;
        free(reply);
        if (hex && (blk = malloc(strlen(hex) / 2 + 1)) && (blen = rupx_unhex(hex, blk, strlen(hex) / 2)) > 0 &&
            (env = malloc((size_t)blen + 64))) {
            rupx_writer ew;
            rupx_writer_init(&ew, env, (size_t)blen + 64);
            rupx_envelope_encode(&ew, net, RUPX_MSG_BLOCK, blk, (size_t)blen);
            if (rupx_bundle_add(&w, env, ew.len) == RUPX_OK) n++;
        } else {
            w.ok = 0;
        }
        free(hash);
        free(hex);
        free(blk);
        free(env);
    }
    if (rupx_bundle_end(&w) != RUPX_OK) return fail(RUPX_ERR_IO);
    fprintf(RUPX_OUT, "{\"exported\":%lu,\"from\":%llu,\"to\":%llu,\"path\":\"%s\"}\n", n, (unsigned long long)from,
           (unsigned long long)to, argv[0]);
    return 0;
}

/* send <address> <amount RUPX> [fee_rate paisa/byte] [--from savings] [--offline [--export=file[:path]|qr|sms]] [--preview]
 * --preview builds and signs the payment to report amount, fee and total, then forgets it: nothing
 * is broadcast or saved, so no coins are set aside (the app's confirm screen). */
int rupx_cli_send(rupx_net net, const char *path, int argc, char **argv) {
    rupx_wallet w;
    rupx_recipient to;
    char pass[256], txhex[65];
    const uint8_t *raw;
    size_t raw_len;
    uint8_t txid[32];
    uint64_t fee, rate = RUPX_DEFAULT_FEERATE;
    uint32_t tip;
    int err, offline = 0, preview = 0, k, pocket = RUPX_POCKET_SPENDING;
    const char *export_how = NULL;
    for (k = 2; k < argc; k++) {
        if (strcmp(argv[k], "--offline") == 0) offline = 1;
        else if (strcmp(argv[k], "--preview") == 0) preview = 1;
        else if (strncmp(argv[k], "--export=", 9) == 0) export_how = argv[k] + 9, offline = 1;
        else if (strcmp(argv[k], "--from") == 0) {
            if (k + 1 >= argc || strcmp(argv[k + 1], "savings") != 0)
                return fail_msg(RUPX_ERR_BAD_CONFIG, "usage: --from savings (the only pocket you can name; omit it to spend normally)");
            pocket = RUPX_POCKET_SAVINGS, k++;
        }
        else rate = strtoull(argv[k], NULL, 10);
    }
    if (pocket == RUPX_POCKET_SAVINGS && offline)
        return fail_msg(RUPX_ERR_BAD_CONFIG, "savings payments are too big for offline QR or SMS (about 8 KB); send them online");
    if (argc < 2 || rupx_dest_decode(net, argv[0], &to.dest)) return fail(RUPX_ERR_BAD_ADDRESS);
    if (!parse_amount(argv[1], &to.amount)) return fail(RUPX_ERR_AMOUNT_RANGE);
    if ((err = load(&w, path, pass, sizeof pass))) return fail(err);
    if ((err = rupx_wallet_sync(&w, rupx_cli_call, &tip)) ||
        (err = rupx_wallet_send(&w, &to, 1, rate, tip, &raw, &raw_len, txid, &fee, pocket))) {
        rupx_wallet_free(&w);
        if (err == RUPX_ERR_BAD_ADDRESS && pocket == RUPX_POCKET_SAVINGS)
            return fail_msg(err, "savings cannot pay a silent-payment address; ask for a key (rupx1q...) or savings address");
        return fail(err);
    }
    if (preview) {
        memzero(pass, sizeof pass);
        rupx_wallet_free(&w); /* not saved: the selected coins stay free */
        fputc('{', RUPX_OUT);
        print_rupx("amount", to.amount, ",");
        print_rupx("fee", fee, ",");
        print_rupx("total", to.amount + fee, "}\n");
        return 0;
    }
    rupx_tohex(txid, 32, txhex);
    if (!offline) {
        char *hex = malloc(2 * raw_len + 1), *reply;
        const char *a[2];
        if (!hex) { rupx_wallet_free(&w); return fail(RUPX_ERR_IO); }
        rupx_tohex(raw, raw_len, hex);
        a[0] = "sendrawtransaction";
        a[1] = hex;
        reply = rupx_cli_call(2, a);
        free(hex);
        if (!reply || strstr(reply, "\"error\"")) {
            /* Not accepted: release the coins and record nothing. */
            fprintf(RUPX_OUT, "%s", reply ? reply : "{\"error\":\"IO\"}\n");
            free(reply);
            rupx_wallet_free(&w);
            return 1;
        }
        free(reply);
        rupx_pay_seen(rupx_wallet_find_hist(&w, txid));
    }
    fprintf(RUPX_OUT, "{\"txid\":\"%s\",\"state\":\"%s\",\"size\":%zu,", txhex,
           rupx_pay_state_name(rupx_wallet_find_hist(&w, txid)->state), raw_len);
    print_rupx("fee", fee, offline ? "," : "}\n");
    if (offline) {
        char *hex = malloc(2 * raw_len + 1);
        if (hex) {
            rupx_tohex(raw, raw_len, hex);
            fprintf(RUPX_OUT, "\"raw\":\"%s\"}\n", hex);
            free(hex);
        }
        if (export_how) export_offline(net, raw, raw_len, txhex, export_how);
    }
    err = rupx_wallet_save(&w, path, pass);
    memzero(pass, sizeof pass);
    rupx_wallet_free(&w);
    return err ? fail(err) : 0;
}

/* Shared with arrange_cmd.c (cli.h). */
int rupx_cli_fail(int err) { return fail(err); }
int rupx_cli_load(rupx_wallet *w, const char *path, char *pass, size_t cap) { return load(w, path, pass, cap); }
int rupx_cli_amount(const char *s, uint64_t *out) { return parse_amount(s, out); }
void rupx_cli_print_rupx(const char *key, uint64_t paisa, const char *sep) { print_rupx(key, paisa, sep); }

int rupx_cli_broadcast(const uint8_t *raw, size_t len) {
    char *hex = malloc(2 * len + 1), *reply;
    const char *a[2];
    int ok;
    if (!hex) return 0;
    rupx_tohex(raw, len, hex);
    a[0] = "sendrawtransaction";
    a[1] = hex;
    reply = rupx_cli_call(2, a);
    free(hex);
    ok = reply && !strstr(reply, "\"error\"");
    if (!ok) fprintf(RUPX_OUT, "%s", reply ? reply : "{\"error\":\"IO\"}\n");
    free(reply);
    return ok;
}

int rupx_cli_pay(rupx_wallet *w, uint32_t tip, const rupx_recipient *to, uint8_t txid[32]) {
    const uint8_t *raw;
    size_t raw_len;
    uint64_t fee;
    int err = rupx_wallet_send(w, to, 1, RUPX_DEFAULT_FEERATE, tip, &raw, &raw_len, txid, &fee, RUPX_POCKET_SPENDING);
    if (err) return err;
    if (!rupx_cli_broadcast(raw, raw_len)) return RUPX_ERR_IO;
    rupx_pay_seen(rupx_wallet_find_hist(w, txid));
    return RUPX_OK;
}
