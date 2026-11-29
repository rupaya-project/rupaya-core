/* `rupx-cli wallet ...` and `rupx-cli send ...` (T071). Output is one JSON object per line. */
#define _POSIX_C_SOURCE 200809L
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <termios.h>
#include <unistd.h>

#include "json.h"
#include "memzero.h"
#include "mine.h"
#include "paystate.h"
#include "rupx/error.h"
#include "rupx/tx.h"
#include "scan.h"
#include "send.h"
#include "wallet.h"

/* Passphrase from RUPX_WALLET_PASSPHRASE, else the terminal with echo off. */
static int get_passphrase(char *out, size_t cap, int confirm) {
    const char *env = getenv("RUPX_WALLET_PASSPHRASE");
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
    printf("\"%s\":\"%llu.%08llu\"%s", key, (unsigned long long)(paisa / 100000000u),
           (unsigned long long)(paisa % 100000000u), sep);
}

static int fail(int err) {
    printf("{\"error\":\"%s\"}\n", rupx_err_name(err));
    return 1;
}

static int load(rupx_wallet *w, const char *path, char *pass, size_t cap) {
    int err = get_passphrase(pass, cap, 0);
    return err ? err : rupx_wallet_load(w, path, pass);
}

static uint32_t node_height(void) {
    const char *argv[1] = {"getinfo"};
    char *r = rupx_cli_call(1, argv);
    uint64_t h = 0;
    if (r) rupx_json_uint(r, "height", &h);
    free(r);
    return (uint32_t)h;
}

static int create_or_restore(rupx_net net, const char *path, const char *phrase, uint32_t birth) {
    rupx_wallet w;
    char pass[256], words[512];
    uint8_t ent[32];
    int err;
    if (access(path, F_OK) == 0) return fail(RUPX_ERR_ALREADY_KNOWN); /* never overwrite a wallet */
    if (phrase) {
        rupx_wallet_keys k;
        if ((err = rupx_keys_from_mnemonic(phrase, &k))) return fail(err);
        memcpy(ent, k.entropy, 32);
        rupx_keys_wipe(&k);
    } else {
        FILE *f = fopen("/dev/urandom", "rb");
        size_t n = f ? fread(ent, 1, 32, f) : 0;
        if (f) fclose(f);
        if (n != 32) return fail(RUPX_ERR_IO);
        birth = node_height() + 1; /* nothing before now can pay a brand-new wallet */
    }
    if ((err = get_passphrase(pass, sizeof pass, 1)) || (err = rupx_wallet_init(&w, net, ent, birth)) ||
        (err = rupx_wallet_save(&w, path, pass)))
        return fail(err);
    if (!phrase) {
        rupx_keys_mnemonic(ent, words, sizeof words);
        printf("{\"words\":\"%s\",\"birth_height\":%u,\"note\":\"write these 24 words down; they are the only backup\"}\n",
               words, birth);
        memzero(words, sizeof words);
    } else {
        printf("{\"restored\":true,\"birth_height\":%u}\n", birth);
    }
    memzero(ent, sizeof ent);
    memzero(pass, sizeof pass);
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

    if (strcmp(cmd, "create") == 0) return create_or_restore(net, path, NULL, 0);
    if (strcmp(cmd, "restore") == 0) {
        if (argc < 2) return fail(RUPX_ERR_BAD_MNEMONIC);
        return create_or_restore(net, path, argv[1], argc > 2 ? (uint32_t)strtoul(argv[2], NULL, 10) : 0);
    }
    if ((err = load(&w, path, pass, sizeof pass))) return fail(err);
    if (w.net != net) { rupx_wallet_free(&w); return fail(RUPX_ERR_BAD_CONFIG); }

    if (strcmp(cmd, "address") == 0 || strcmp(cmd, "mineaddress") == 0) {
        char addr[RUPX_ADDRESS_MAX], hex[65];
        if (cmd[0] == 'a') {
            rupx_address_encode(net, w.keys.B_scan, w.keys.B_spend, addr, sizeof addr);
            printf("{\"address\":\"%s\"}\n", addr);
        } else {
            rupx_tohex(w.keys.mining_x, 32, hex);
            printf("{\"mining_key\":\"%s\"}\n", hex);
        }
        rupx_wallet_free(&w);
        return 0;
    }

    if ((err = rupx_wallet_sync(&w, rupx_cli_call, &tip))) {
        rupx_wallet_free(&w);
        return fail(err);
    }
    if (strcmp(cmd, "sync") == 0 || strcmp(cmd, "balance") == 0) {
        uint64_t spendable, pending, total = rupx_wallet_balance(&w, tip, &spendable, &pending);
        printf("{\"height\":%u,", tip);
        print_rupx("balance", total, ",");
        print_rupx("spendable", spendable, ",");
        print_rupx("pending_out", pending, "}\n");
    } else if (strcmp(cmd, "history") == 0) {
        for (i = 0; i < w.n_hist; i++) {
            char hex[65];
            const rupx_whist *h = &w.hist[i];
            uint64_t mag = h->delta < 0 ? (uint64_t)(-h->delta) : (uint64_t)h->delta;
            rupx_tohex(h->txid, 32, hex);
            printf("{\"txid\":\"%s\",\"state\":\"%s\",\"confirmations\":%u,\"direction\":\"%s\",", hex,
                   rupx_pay_state_name(h->state), rupx_pay_confirmations(h, tip), h->outgoing ? "out" : "in");
            print_rupx("amount", mag, "}\n");
        }
    } else if (strcmp(cmd, "coins") == 0) {
        for (i = 0; i < w.n_coins; i++) {
            char tx[65], x[65];
            const rupx_wcoin *c = &w.coins[i];
            if (c->state == RUPX_COIN_SPENT) continue;
            rupx_tohex(c->txid, 32, tx);
            rupx_tohex(c->x, 32, x);
            printf("{\"outpoint\":\"%s:%u\",\"key\":\"%s\",\"height\":%u,\"kind\":\"%s\",\"state\":\"%s\",", tx, c->index, x,
                   c->height, c->kind == RUPX_COIN_MINING ? "mining" : "silent", c->state ? "pending" : "unspent");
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

/* send <address> <amount RUPX> [fee_rate paisa/byte] [--offline] */
int rupx_cli_send(rupx_net net, const char *path, int argc, char **argv) {
    rupx_wallet w;
    rupx_recipient to;
    char pass[256], txhex[65];
    const uint8_t *raw;
    size_t raw_len;
    uint8_t txid[32];
    uint64_t fee, rate = RUPX_DEFAULT_FEERATE;
    uint32_t tip;
    int err, offline = 0, k;
    for (k = 2; k < argc; k++) {
        if (strcmp(argv[k], "--offline") == 0) offline = 1;
        else rate = strtoull(argv[k], NULL, 10);
    }
    if (argc < 2 || rupx_address_decode(net, argv[0], to.B_scan, to.B_spend)) return fail(RUPX_ERR_BAD_ADDRESS);
    if (!parse_amount(argv[1], &to.amount)) return fail(RUPX_ERR_AMOUNT_RANGE);
    if ((err = load(&w, path, pass, sizeof pass))) return fail(err);
    if ((err = rupx_wallet_sync(&w, rupx_cli_call, &tip)) ||
        (err = rupx_wallet_send(&w, &to, 1, rate, tip, &raw, &raw_len, txid, &fee))) {
        rupx_wallet_free(&w);
        return fail(err);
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
            printf("%s", reply ? reply : "{\"error\":\"IO\"}\n");
            free(reply);
            rupx_wallet_free(&w);
            return 1;
        }
        free(reply);
        rupx_pay_seen(rupx_wallet_find_hist(&w, txid));
    }
    printf("{\"txid\":\"%s\",\"state\":\"%s\",\"size\":%zu,", txhex,
           rupx_pay_state_name(rupx_wallet_find_hist(&w, txid)->state), raw_len);
    print_rupx("fee", fee, offline ? "," : "}\n");
    if (offline) {
        char *hex = malloc(2 * raw_len + 1);
        if (hex) {
            rupx_tohex(raw, raw_len, hex);
            printf("\"raw\":\"%s\"}\n", hex);
            free(hex);
        }
    }
    err = rupx_wallet_save(&w, path, pass);
    memzero(pass, sizeof pass);
    rupx_wallet_free(&w);
    return err ? fail(err) : 0;
}
