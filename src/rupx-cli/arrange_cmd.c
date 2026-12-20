/* `rupx-cli arrange|pst|swap ...` (T102-T105, US4). Output is one JSON object per line.
 *
 *   arrange joint <k> <key>,<key>,...          arrange escrow <buyer> <seller> <arbiter>
 *   arrange inherit <owner> <period> <k> <heir>,<heir>,...   period: N blocks, or Nd days
 *   arrange htlc <sha256 hash> <recipient> <locktime height> <refund>
 *   arrange add <script hex>     arrange list     arrange refresh <id|due>
 *   pst create <id> <address>:<amount|rest> ... [--path=P] [--preimage=HEX] [--fee=N] [--out=FILE]
 *   pst sign <pst> [--out=FILE]    pst combine <out file> <pst>...    pst show <pst>
 *   pst finalize <pst> [--offline]
 *   swap secret    swap key    swap lock <hash> <their key> <blocks or @height> <amount>
 *   swap claim <id> <preimage>    swap refund <id>    swap status <id>
 * A key is 64 hex characters (x-only) or a key address (`wallet keyaddress`). An id is the
 * arrangement's script hash, a unique prefix of it (8+ hex), or its address. A <pst> is a file or
 * the "RUPX:" text from a QR code. */
#define _POSIX_C_SOURCE 200809L
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "cli.h"
#include "inherit.h"
#include "json.h"
#include "memzero.h"
#include "mine.h"
#include "pst.h"
#include "rupx/error.h"
#include "rupx/hash.h"
#include "rupx/offline.h"
#include "scan.h"
#include "templates.h"

#define fail rupx_cli_fail

static int parse_key(rupx_net net, const char *s, uint8_t out[32]) {
    rupx_dest d;
    if (strlen(s) == 64 && rupx_unhex(s, out, 32) == 32) return 1;
    if (rupx_dest_decode(net, s, &d) == RUPX_OK && d.kind == RUPX_DEST_KEY) {
        memcpy(out, d.payload, 32);
        return 1;
    }
    return 0;
}

static int parse_keys(rupx_net net, const char *list, rupx_tpl *t) {
    char buf[2048], *tok, *save = NULL;
    snprintf(buf, sizeof buf, "%s", list);
    t->n = 0;
    for (tok = strtok_r(buf, ",", &save); tok; tok = strtok_r(NULL, ",", &save)) {
        if (t->n == RUPX_TPL_MAX_KEYS || !parse_key(net, tok, t->keys[t->n])) return 0;
        t->n++;
    }
    return t->n > 0;
}

static rupx_warr *find_arg(rupx_wallet *w, rupx_net net, const char *s) {
    rupx_dest d;
    size_t i, len = strlen(s);
    rupx_warr *hit = NULL;
    char hex[65];
    if (rupx_dest_decode(net, s, &d) == RUPX_OK && d.kind == RUPX_DEST_SCRIPT) return rupx_wallet_find_arr(w, d.payload);
    if (len < 8 || len > 64) return NULL;
    for (i = 0; i < w->n_arr; i++) {
        rupx_tohex(w->arr[i].id, 32, hex);
        if (strncmp(hex, s, len) == 0) {
            if (hit) return NULL; /* ambiguous prefix */
            hit = &w->arr[i];
        }
    }
    return hit;
}

/* 1 if x is our arrangement key, or (for swaps) one of our §7.2 swap keys; *swap gets its index or -1. */
static int is_mine(rupx_wallet *w, const uint8_t x[32], int64_t *swap) {
    uint32_t i;
    if (swap) *swap = -1;
    if (memcmp(x, w->keys.arrange_x, 32) == 0) return 1;
    if (!rupx_wallet_swap_find(w, x, &i)) return 0;
    if (swap) *swap = i;
    return 1;
}

static int mine_role(rupx_wallet *w, const rupx_tpl *t, char *out, size_t cap) {
    const uint8_t *me = w->keys.arrange_x;
    size_t i;
    out[0] = '\0';
    if (t->kind == RUPX_TPL_INHERIT && memcmp(t->owner, me, 32) == 0) snprintf(out, cap, "owner");
    if (t->kind == RUPX_TPL_HTLC && is_mine(w, t->recipient, NULL)) snprintf(out, cap, "recipient");
    if (t->kind == RUPX_TPL_HTLC && is_mine(w, t->refund, NULL)) snprintf(out, cap, "refund");
    for (i = 0; !out[0] && t->kind != RUPX_TPL_HTLC && i < t->n; i++)
        if (memcmp(t->keys[i], me, 32) == 0) snprintf(out, cap, t->kind == RUPX_TPL_INHERIT ? "heir" : "signer");
    return out[0] != 0;
}

static void print_arr(rupx_net net, rupx_wallet *w, const rupx_warr *a, uint32_t tip, int with_coins) {
    char id[65], addr[RUPX_ADDRESS_MAX], role[16], *script = malloc(2 * a->script_len + 1);
    rupx_tpl t;
    uint64_t locked = 0;
    size_t i;
    rupx_tohex(a->id, 32, id);
    rupx_scriptaddr_encode(net, a->id, addr, sizeof addr);
    rupx_tpl_parse(a->script, a->script_len, &t);
    mine_role(w, &t, role, sizeof role);
    if (script) rupx_tohex(a->script, a->script_len, script);
    fprintf(RUPX_OUT, "{\"id\":\"%s\",\"kind\":\"%s\",\"address\":\"%s\",\"role\":\"%s\",", id, rupx_tpl_kind_name(t.kind), addr,
           role[0] ? role : "watching");
    if (t.kind != RUPX_TPL_HTLC) fprintf(RUPX_OUT, "\"k\":%u,\"n\":%u,", t.k, t.n);
    if (t.kind == RUPX_TPL_INHERIT)
        fprintf(RUPX_OUT, "\"period\":\"%u %s\",", t.csv & 0xffff, t.csv & (1u << 22) ? "x 512 seconds" : "blocks");
    if (t.kind == RUPX_TPL_HTLC) {
        char h[65];
        rupx_tohex(t.hash, 32, h);
        fprintf(RUPX_OUT, "\"hash\":\"%s\",\"refund_from_height\":%u,", h, t.locktime);
        if (a->has_preimage) {
            rupx_tohex(a->preimage, 32, h);
            fprintf(RUPX_OUT, "\"preimage\":\"%s\",", h);
        }
    }
    if (with_coins) {
        for (i = 0; i < w->n_coins; i++)
            if (w->coins[i].kind == RUPX_COIN_SCRIPT && w->coins[i].state != RUPX_COIN_SPENT &&
                memcmp(w->coins[i].x, a->id, 32) == 0)
                locked += w->coins[i].amount;
        rupx_cli_print_rupx("amount", locked, ",");
        if (t.kind == RUPX_TPL_INHERIT) {
            rupx_inherit_item it[64];
            size_t n = rupx_inherit_status(w, tip, it, 64);
            int64_t left = INT64_MAX;
            for (i = 0; i < n; i++)
                if (it[i].arr == a && it[i].blocks_left < left) left = it[i].blocks_left;
            if (left != INT64_MAX)
                fprintf(RUPX_OUT, "\"heirs_can_claim_in_blocks\":%lld,\"refresh_due\":%s,", (long long)(left > 0 ? left : 0),
                       left <= (int64_t)(t.csv & 0xffff) / 4 ? "true" : "false");
        }
    }
    fprintf(RUPX_OUT, "\"script\":\"%s\"}\n", script ? script : "");
    free(script);
}

static int sync_wallet(rupx_wallet *w, uint32_t *tip) {
    int err = rupx_wallet_sync(w, rupx_cli_call, tip);
    if (!err) rupx_inherit_warn(w, *tip, stderr);
    return err;
}

/* Add the arrangement, rescan if it is new (coins may already be waiting), and show it. */
static int add_and_show(rupx_net net, rupx_wallet *w, const rupx_tpl *t, const uint8_t *script, size_t len) {
    uint8_t s[RUPX_TPL_MAX_SCRIPT], id[32];
    uint32_t tip;
    rupx_warr *a;
    int err, is_new;
    if (!script) {
        if (!(len = rupx_tpl_script(t, s, sizeof s))) return RUPX_ERR_RANGE;
        script = s;
    } else {
        rupx_tpl check;
        if ((err = rupx_tpl_parse(script, len, &check))) return err; /* only templates we can sign for */
    }
    rupx_script_hash(script, len, id);
    is_new = rupx_wallet_find_arr(w, id) == NULL;
    if (!(a = rupx_wallet_add_arr(w, script, len))) return RUPX_ERR_IO;
    if (is_new) rupx_wallet_rescan(w);
    if ((err = sync_wallet(w, &tip))) return err;
    print_arr(net, w, rupx_wallet_find_arr(w, id), tip, 1);
    return RUPX_OK;
}

/* Unspent, not-pending coins of an arrangement. */
static size_t arr_coins(const rupx_wallet *w, const rupx_warr *a, rupx_pst_coin *out, size_t cap, uint64_t *total) {
    size_t i, n = 0;
    *total = 0;
    for (i = 0; i < w->n_coins && n < cap; i++) {
        const rupx_wcoin *c = &w->coins[i];
        if (c->kind != RUPX_COIN_SCRIPT || c->state != RUPX_COIN_UNSPENT || memcmp(c->x, a->id, 32) != 0) continue;
        memcpy(out[n].txid, c->txid, 32);
        out[n].index = c->index;
        out[n].amount = c->amount;
        *total += c->amount;
        n++;
    }
    return n;
}

static int default_path(rupx_wallet *w, const rupx_tpl *t) {
    if (t->kind == RUPX_TPL_JOINT) return RUPX_PATH_JOINT;
    if (t->kind == RUPX_TPL_INHERIT) return memcmp(t->owner, w->keys.arrange_x, 32) == 0 ? RUPX_PATH_OWNER : RUPX_PATH_HEIRS;
    return is_mine(w, t->recipient, NULL) ? RUPX_PATH_CLAIM : RUPX_PATH_REFUND;
}

/* "<address>:<amount|rest>" -> output (amount 0 marks "rest"). Silent-payment addresses are refused:
 * a transaction spending only arrangement outputs has no key input to derive them from (§9.2). */
static int parse_out(rupx_net net, const char *arg, rupx_pst_out *o, int *is_rest) {
    char buf[300], *colon;
    rupx_dest d;
    snprintf(buf, sizeof buf, "%s", arg);
    if (!(colon = strrchr(buf, ':'))) return RUPX_ERR_BAD_ADDRESS;
    *colon = '\0';
    if (rupx_dest_decode(net, buf, &d)) return RUPX_ERR_BAD_ADDRESS;
    if (d.kind == RUPX_DEST_SP) {
        fprintf(stderr, "a payment out of an arrangement cannot go to a silent-payment address; "
                        "ask the recipient for their key address (rupx-cli wallet keyaddress)\n");
        return RUPX_ERR_BAD_ADDRESS;
    }
    o->type = rupx_dest_output_type(d.kind);
    memcpy(o->payload, d.payload, 32);
    *is_rest = strcmp(colon + 1, "rest") == 0;
    o->amount = 0;
    return *is_rest || rupx_cli_amount(colon + 1, &o->amount) ? RUPX_OK : RUPX_ERR_AMOUNT_RANGE;
}

/* --- PST transport: a file (raw bytes) or "RUPX:" text (base45, fits QR codes) --- */
static int read_pst(const char *arg, rupx_pst *p) {
    uint8_t *buf;
    long n;
    int err;
    if (!(buf = malloc(1 << 20))) return RUPX_ERR_IO;
    if (strncmp(arg, RUPX_TEXT_PREFIX, strlen(RUPX_TEXT_PREFIX)) == 0) {
        n = rupx_text_decode(arg, buf, 1 << 20);
    } else {
        FILE *f = fopen(arg, "rb");
        n = f ? (long)fread(buf, 1, 1 << 20, f) : -1;
        if (f) fclose(f);
    }
    err = n > 0 ? rupx_pst_parse(p, buf, (size_t)n) : RUPX_ERR_IO;
    free(buf);
    return err;
}

static int write_pst(const rupx_pst *p, const char *path) {
    uint8_t *ser;
    size_t len;
    FILE *f;
    int err = rupx_pst_serialize(p, &ser, &len);
    if (err) return err;
    if (!(f = fopen(path, "wb")) || fwrite(ser, 1, len, f) != len) err = RUPX_ERR_IO;
    if (f && fclose(f) != 0) err = RUPX_ERR_IO;
    free(ser);
    return err;
}

/* What a co-signer must check before signing: where the money goes and the fee. */
static void show_pst(rupx_net net, const rupx_pst *p, const char *path) {
    static rupx_txin in[RUPX_PST_MAX_IN];
    static rupx_txout out[RUPX_PST_MAX_OUT + 1];
    rupx_tx tx;
    uint64_t total_in = 0, total_out = 0;
    size_t i;
    char *text = NULL;
    uint8_t *ser;
    size_t len;
    if (rupx_pst_tx(p, &tx, in, out)) return;
    for (i = 0; i < p->n_in; i++) total_in += p->in[i].amount;
    fprintf(RUPX_OUT, "{\"inputs\":%zu,\"path\":\"%s\",\"outputs\":[", p->n_in, rupx_tpl_path_name(p->in[0].path));
    for (i = 0; i < tx.n_out; i++) {
        char addr[RUPX_ADDRESS_MAX];
        int back = out[i].type == RUPX_PAY_SCRIPT && memcmp(out[i].payload, p->in[0].payload, 32) == 0;
        if (out[i].type == RUPX_PAY_KEY) rupx_keyaddr_encode(net, out[i].payload, addr, sizeof addr);
        else if (out[i].type == RUPX_PAY_PQ) rupx_pqaddr_encode(net, out[i].payload, addr, sizeof addr);
        else rupx_scriptaddr_encode(net, out[i].payload, addr, sizeof addr);
        fprintf(RUPX_OUT, "%s{\"address\":\"%s\",%s", i ? "," : "", addr, back ? "\"back_to_arrangement\":true," : "");
        rupx_cli_print_rupx("amount", out[i].amount, "}");
        total_out += out[i].amount;
    }
    fprintf(RUPX_OUT, "],");
    rupx_cli_print_rupx("fee", total_in - total_out, ",");
    fprintf(RUPX_OUT, "\"locktime\":%llu,\"signatures_missing\":%zu", (unsigned long long)tx.locktime, rupx_pst_missing(p));
    if (path) fprintf(RUPX_OUT, ",\"file\":\"%s\"", path);
    if (rupx_pst_serialize(p, &ser, &len) == RUPX_OK) {
        size_t cap = len * 2 + 64;
        if ((text = malloc(cap)) && rupx_text_encode(ser, len, text, cap) == RUPX_OK) fprintf(RUPX_OUT, ",\"text\":\"%s\"", text);
        free(ser);
    }
    free(text);
    fprintf(RUPX_OUT, "}\n");
}

/* Mark the arrangement coins a finalised transaction spends as pending in this wallet. */
static void mark_pending(rupx_wallet *w, const uint8_t *raw, size_t len) {
    static rupx_txin in[RUPX_PST_MAX_IN];
    static rupx_txout out[RUPX_PST_MAX_OUT + 1];
    rupx_tx tx;
    size_t i;
    if (rupx_tx_parse(&tx, raw, len, in, RUPX_PST_MAX_IN, out, RUPX_PST_MAX_OUT + 1)) return;
    for (i = 0; i < tx.n_in; i++) {
        rupx_wcoin *c = rupx_wallet_find_coin(w, in[i].prev_txid, in[i].prev_index);
        if (c && c->state == RUPX_COIN_UNSPENT) c->state = RUPX_COIN_PENDING;
    }
}

static int finalize_and_send(rupx_wallet *w, const rupx_pst *p, int offline) {
    uint8_t *raw, txid[32];
    size_t len;
    char hex[65];
    static rupx_txin in[RUPX_PST_MAX_IN];
    static rupx_txout out[RUPX_PST_MAX_OUT + 1];
    rupx_tx tx;
    int err = rupx_pst_finalize(p, &raw, &len);
    if (err) return fail(err);
    if (rupx_tx_parse(&tx, raw, len, in, RUPX_PST_MAX_IN, out, RUPX_PST_MAX_OUT + 1)) { free(raw); return fail(RUPX_ERR_RANGE); }
    rupx_txid(&tx, txid);
    rupx_tohex(txid, 32, hex);
    if (offline) {
        char *rh = malloc(2 * len + 1);
        if (rh) {
            rupx_tohex(raw, len, rh);
            fprintf(RUPX_OUT, "{\"txid\":\"%s\",\"state\":\"SIGNED_OFFLINE\",\"raw\":\"%s\"}\n", hex, rh);
            free(rh);
        }
    } else if (!rupx_cli_broadcast(raw, len)) {
        free(raw);
        return 1;
    } else {
        fprintf(RUPX_OUT, "{\"txid\":\"%s\",\"state\":\"SEEN_BY_NETWORK\",\"size\":%zu}\n", hex, len);
    }
    mark_pending(w, raw, len);
    free(raw);
    return 0;
}

/* Sign with the arrangement key, and with each of our swap keys an HTLC input names. */
static int sign_ours(rupx_wallet *w, rupx_pst *p, size_t *n) {
    size_t i, k, more;
    int err = rupx_pst_sign(p, w->keys.arrange, n);
    for (i = 0; !err && i < p->n_in; i++) {
        const uint8_t *keys[2] = {p->in[i].tpl.recipient, p->in[i].tpl.refund};
        if (p->in[i].tpl.kind != RUPX_TPL_HTLC) continue;
        for (k = 0; !err && k < 2; k++) {
            int64_t idx;
            uint8_t sk[32];
            if (!is_mine(w, keys[k], &idx) || idx < 0) continue;
            if (!(err = rupx_wallet_swap_secret(w, (uint32_t)idx, sk)) && !(err = rupx_pst_sign(p, sk, &more))) *n += more;
            memzero(sk, sizeof sk);
        }
    }
    return err;
}

/* Spend an arrangement by a path this wallet can sign alone: sweep it all to `dest`. */
static int spend_alone(rupx_wallet *w, rupx_warr *a, int path, const uint8_t *preimage, const rupx_pst_out *dest) {
    static rupx_pst p;
    rupx_pst_coin coins[RUPX_PST_MAX_IN];
    uint64_t total, fee;
    size_t n = arr_coins(w, a, coins, RUPX_PST_MAX_IN, &total), signed_n;
    int err, rc;
    if (n == 0) return fail(RUPX_ERR_INSUFFICIENT_FUNDS);
    if ((err = rupx_pst_build(&p, a->script, a->script_len, path, preimage, coins, n, NULL, 0, dest, RUPX_DEFAULT_FEERATE,
                              RUPX_DUST, &fee)) ||
        (err = sign_ours(w, &p, &signed_n))) {
        rupx_pst_free(&p);
        return fail(err);
    }
    rc = rupx_pst_missing(&p) ? fail(RUPX_ERR_INVALID_SIG) : finalize_and_send(w, &p, 0);
    rupx_pst_free(&p);
    return rc;
}

static int cmd_arrange(rupx_net net, rupx_wallet *w, int argc, char **argv) {
    const char *cmd = argc ? argv[0] : "";
    rupx_tpl t;
    uint32_t tip;
    int err;
    memset(&t, 0, sizeof t);
    if (strcmp(cmd, "joint") == 0 || strcmp(cmd, "escrow") == 0) {
        t.kind = RUPX_TPL_JOINT;
        if (cmd[0] == 'j') {
            if (argc < 3 || !parse_keys(net, argv[2], &t)) return fail(RUPX_ERR_INVALID_KEY);
            t.k = (uint8_t)atoi(argv[1]);
        } else { /* buyer, seller, arbiter: any two release the funds */
            char list[1024];
            if (argc < 4) return fail(RUPX_ERR_INVALID_KEY);
            snprintf(list, sizeof list, "%s,%s,%s", argv[1], argv[2], argv[3]);
            if (!parse_keys(net, list, &t)) return fail(RUPX_ERR_INVALID_KEY);
            t.k = 2;
        }
    } else if (strcmp(cmd, "inherit") == 0) {
        size_t pl;
        unsigned long v;
        t.kind = RUPX_TPL_INHERIT;
        if (argc < 5 || !parse_key(net, argv[1], t.owner) || !parse_keys(net, argv[4], &t)) return fail(RUPX_ERR_INVALID_KEY);
        pl = strlen(argv[2]);
        v = strtoul(argv[2], NULL, 10);
        if (pl && argv[2][pl - 1] == 'd') { /* days -> 512-second units (§2.4), at most ~388 days */
            v = (v * 86400 + 511) / 512;
            if (v == 0 || v > 0xffff) return fail(RUPX_ERR_RANGE);
            t.csv = (1u << 22) | (uint32_t)v;
        } else {
            if (v == 0 || v > 0xffff) return fail(RUPX_ERR_RANGE); /* blocks: at most 65,535 (~91 days) */
            t.csv = (uint32_t)v;
        }
        t.k = (uint8_t)atoi(argv[3]);
    } else if (strcmp(cmd, "htlc") == 0) {
        t.kind = RUPX_TPL_HTLC;
        if (argc < 5 || rupx_unhex(argv[1], t.hash, 32) != 32 || !parse_key(net, argv[2], t.recipient) ||
            !parse_key(net, argv[4], t.refund))
            return fail(RUPX_ERR_INVALID_KEY);
        t.locktime = (uint32_t)strtoul(argv[3], NULL, 10);
    } else if (strcmp(cmd, "add") == 0) {
        uint8_t s[RUPX_TPL_MAX_SCRIPT];
        long n = argc > 1 ? rupx_unhex(argv[1], s, sizeof s) : -1;
        if (n <= 0) return fail(RUPX_ERR_SCRIPT_HASH);
        return (err = add_and_show(net, w, NULL, s, (size_t)n)) ? fail(err) : 0;
    } else if (strcmp(cmd, "list") == 0) {
        size_t i;
        if ((err = sync_wallet(w, &tip))) return fail(err);
        for (i = 0; i < w->n_arr; i++) print_arr(net, w, &w->arr[i], tip, 1);
        return 0;
    } else if (strcmp(cmd, "refresh") == 0) {
        /* The owner moves the coins back into the same arrangement: the heirs' clock restarts. */
        rupx_inherit_item it[64];
        size_t n, i, done = 0;
        int rc = 0;
        if (argc < 2) return fail(RUPX_ERR_RANGE);
        if ((err = sync_wallet(w, &tip))) return fail(err);
        n = rupx_inherit_status(w, tip, it, 64);
        for (i = 0; i < w->n_arr; i++) {
            rupx_warr *a = &w->arr[i];
            rupx_pst_out back;
            size_t k;
            int want = 0;
            for (k = 0; k < n; k++)
                if (it[k].arr == a && it[k].owner && (strcmp(argv[1], "due") == 0 ? it[k].due : 1)) want = 1;
            if (!want || (strcmp(argv[1], "due") != 0 && find_arg(w, net, argv[1]) != a)) continue;
            back.type = RUPX_PAY_SCRIPT;
            memcpy(back.payload, a->id, 32);
            rc |= spend_alone(w, a, RUPX_PATH_OWNER, NULL, &back);
            done++;
        }
        if (!done && strcmp(argv[1], "due") != 0) return fail(RUPX_ERR_MISSING_INPUT); /* nothing of ours to refresh */
        if (!done) fprintf(RUPX_OUT, "{\"refreshed\":0}\n");
        return rc;
    } else {
        return fail(RUPX_ERR_BAD_CONFIG);
    }
    return (err = add_and_show(net, w, &t, NULL, 0)) ? fail(err) : 0;
}

static int cmd_pst(rupx_net net, rupx_wallet *w, int argc, char **argv) {
    static rupx_pst p, q;
    const char *cmd = argc ? argv[0] : "", *outp = NULL;
    uint32_t tip;
    int err, k, offline = 0;
    for (k = 1; k < argc; k++) {
        if (strncmp(argv[k], "--out=", 6) == 0) outp = argv[k] + 6;
        if (strcmp(argv[k], "--offline") == 0) offline = 1;
    }
    if (strcmp(cmd, "create") == 0) {
        rupx_warr *a;
        rupx_tpl t;
        rupx_pst_coin coins[RUPX_PST_MAX_IN];
        rupx_pst_out outs[RUPX_PST_MAX_OUT], rest;
        uint8_t pre[32];
        uint64_t total, fee, rate = RUPX_DEFAULT_FEERATE;
        size_t n_out = 0, n;
        int path = -1, has_rest = 0, has_pre = 0;
        char def[80], id[65];
        if (argc < 3) return fail(RUPX_ERR_RANGE);
        if ((err = sync_wallet(w, &tip))) return fail(err);
        if (!(a = find_arg(w, net, argv[1]))) return fail(RUPX_ERR_MISSING_INPUT);
        rupx_tpl_parse(a->script, a->script_len, &t);
        for (k = 2; k < argc; k++) {
            if (strncmp(argv[k], "--path=", 7) == 0) path = rupx_tpl_path_from_name(argv[k] + 7);
            else if (strncmp(argv[k], "--preimage=", 11) == 0) has_pre = rupx_unhex(argv[k] + 11, pre, 32) == 32;
            else if (strncmp(argv[k], "--fee=", 6) == 0) rate = strtoull(argv[k] + 6, NULL, 10);
            else if (strncmp(argv[k], "--", 2) == 0) continue;
            else {
                rupx_pst_out o;
                int is_rest;
                if ((err = parse_out(net, argv[k], &o, &is_rest))) return fail(err);
                if (is_rest) {
                    if (has_rest) return fail(RUPX_ERR_RANGE);
                    rest = o;
                    has_rest = 1;
                } else {
                    if (n_out == RUPX_PST_MAX_OUT) return fail(RUPX_ERR_RANGE);
                    outs[n_out++] = o;
                }
            }
        }
        if (path < 0) path = default_path(w, &t);
        /* Leaving the arrangement (heirs, claim, refund) must say where the rest goes: change
         * sent back would restart an inheritance clock or re-lock a swap. */
        if ((path == RUPX_PATH_HEIRS || path == RUPX_PATH_CLAIM || path == RUPX_PATH_REFUND) && !has_rest) {
            fprintf(stderr, "this path empties the arrangement: give one destination as <address>:rest\n");
            return fail(RUPX_ERR_RANGE);
        }
        if (!(n = arr_coins(w, a, coins, RUPX_PST_MAX_IN, &total))) return fail(RUPX_ERR_INSUFFICIENT_FUNDS);
        if ((err = rupx_pst_build(&p, a->script, a->script_len, path, has_pre ? pre : NULL, coins, n, outs, n_out,
                                  has_rest ? &rest : NULL, rate, RUPX_DUST, &fee)))
            return fail(err);
        rupx_tohex(a->id, 32, id);
        snprintf(def, sizeof def, "%.16s.rupxpst", id);
        if (!outp) outp = def;
        if ((err = write_pst(&p, outp))) { rupx_pst_free(&p); return fail(err); }
        show_pst(net, &p, outp);
        rupx_pst_free(&p);
        return 0;
    }
    if (argc < 2) return fail(RUPX_ERR_RANGE);
    if (strcmp(cmd, "combine") == 0) {
        if (argc < 4 || (err = read_pst(argv[2], &p))) return fail(argc < 4 ? RUPX_ERR_RANGE : err);
        for (k = 3; k < argc; k++) {
            if ((err = read_pst(argv[k], &q)) || (err = rupx_pst_combine(&p, &q))) {
                rupx_pst_free(&p);
                rupx_pst_free(&q);
                return fail(err);
            }
            rupx_pst_free(&q);
        }
        if ((err = write_pst(&p, argv[1]))) { rupx_pst_free(&p); return fail(err); }
        show_pst(net, &p, argv[1]);
        rupx_pst_free(&p);
        return 0;
    }
    if ((err = read_pst(argv[1], &p))) return fail(err);
    if (strcmp(cmd, "show") == 0) {
        show_pst(net, &p, NULL);
    } else if (strcmp(cmd, "sign") == 0) {
        size_t n;
        const char *dst = outp ? outp : strncmp(argv[1], RUPX_TEXT_PREFIX, strlen(RUPX_TEXT_PREFIX)) ? argv[1] : "signed.rupxpst";
        if ((err = sign_ours(w, &p, &n)) || (err = write_pst(&p, dst))) { rupx_pst_free(&p); return fail(err); }
        if (n == 0) fprintf(stderr, "this wallet's key has nothing (more) to sign here\n");
        show_pst(net, &p, dst);
    } else if (strcmp(cmd, "finalize") == 0) {
        if (!offline && (err = sync_wallet(w, &tip))) { rupx_pst_free(&p); return fail(err); }
        err = finalize_and_send(w, &p, offline);
        rupx_pst_free(&p);
        return err;
    } else {
        rupx_pst_free(&p);
        return fail(RUPX_ERR_BAD_CONFIG);
    }
    rupx_pst_free(&p);
    return 0;
}

static int cmd_swap(rupx_net net, rupx_wallet *w, int argc, char **argv) {
    const char *cmd = argc ? argv[0] : "";
    uint32_t tip;
    int err;
    rupx_warr *a;
    rupx_tpl t;
    rupx_pst_out me;
    me.type = RUPX_PAY_KEY;
    memcpy(me.payload, w->keys.arrange_x, 32);
    if (strcmp(cmd, "lock") == 0) {
        /* An HTLC paying them with the preimage, or us after <blocks>; funded from our coins. */
        rupx_recipient to;
        uint8_t script[RUPX_TPL_MAX_SCRIPT], txid[32];
        size_t len;
        uint64_t amount;
        unsigned long blocks;
        char hex[65];
        memset(&t, 0, sizeof t);
        t.kind = RUPX_TPL_HTLC;
        if (argc < 5 || rupx_unhex(argv[1], t.hash, 32) != 32 || !parse_key(net, argv[2], t.recipient))
            return fail(RUPX_ERR_INVALID_KEY);
        /* <blocks> from the tip, or @<height>: the exact refund height a swap app agreed on */
        blocks = strtoul(argv[3] + (argv[3][0] == '@'), NULL, 10);
        if (blocks == 0 || (argv[3][0] != '@' && blocks > 100000) || !rupx_cli_amount(argv[4], &amount))
            return fail(RUPX_ERR_RANGE);
        if ((err = sync_wallet(w, &tip))) return fail(err);
        if (argv[3][0] == '@') { /* in the future, and no further than the relative form allows */
            if (blocks <= tip || blocks - tip > 100000) return fail(RUPX_ERR_RANGE);
            blocks -= tip;
        }
        { /* §7.2: a fresh refund key for every lock */
            uint32_t idx;
            if ((err = rupx_wallet_swap_issue(w, &idx, t.refund))) return fail(err);
        }
        t.locktime = tip + (uint32_t)blocks;
        if (!(len = rupx_tpl_script(&t, script, sizeof script)) || !(a = rupx_wallet_add_arr(w, script, len)))
            return fail(RUPX_ERR_IO);
        memset(&to, 0, sizeof to);
        to.dest.kind = RUPX_DEST_SCRIPT;
        memcpy(to.dest.payload, a->id, 32);
        to.amount = amount;
        if ((err = rupx_cli_pay(w, tip, &to, txid))) return fail(err);
        rupx_tohex(txid, 32, hex);
        fprintf(RUPX_OUT, "{\"funding_txid\":\"%s\",", hex);
        rupx_cli_print_rupx("amount", amount, ",");
        fprintf(RUPX_OUT, "\"note\":\"send the script below to the other party; they check it with arrange add before locking "
               "their side, which must refund later than height %u\"}\n", t.locktime);
        print_arr(net, w, a, tip, 0);
        return 0;
    }
    if (strcmp(cmd, "key") == 0) { /* §7.2: a fresh key to hand the other side, one per swap */
        uint8_t x[32];
        uint32_t idx;
        char hex[65], addr[RUPX_ADDRESS_MAX];
        if ((err = rupx_wallet_swap_issue(w, &idx, x))) return fail(err);
        rupx_tohex(x, 32, hex);
        rupx_keyaddr_encode(net, x, addr, sizeof addr);
        fprintf(RUPX_OUT, "{\"key\":\"%s\",\"address\":\"%s\",\"index\":%u,\"note\":\"give this key to the other side "
               "for one swap only; ask for a new one for the next\"}\n", hex, addr, idx);
        return 0;
    }
    if (strcmp(cmd, "secret") == 0) {
        uint8_t pre[32], h[32];
        char ph[65], hh[65];
        FILE *f = fopen("/dev/urandom", "rb");
        size_t n = f ? fread(pre, 1, 32, f) : 0;
        if (f) fclose(f);
        if (n != 32) return fail(RUPX_ERR_IO);
        rupx_sha256(pre, 32, h);
        rupx_tohex(pre, 32, ph);
        rupx_tohex(h, 32, hh);
        fprintf(RUPX_OUT, "{\"preimage\":\"%s\",\"hash\":\"%s\",\"note\":\"keep the preimage secret until you claim; share only "
               "the hash. The other chain's HTLC must check SIZE 32 and SHA256 of the same hash\"}\n", ph, hh);
        memzero(pre, sizeof pre);
        memzero(ph, sizeof ph);
        return 0;
    }
    if (argc < 2) return fail(RUPX_ERR_RANGE);
    if ((err = sync_wallet(w, &tip))) return fail(err);
    if (!(a = find_arg(w, net, argv[1])) || rupx_tpl_parse(a->script, a->script_len, &t) || t.kind != RUPX_TPL_HTLC)
        return fail(RUPX_ERR_MISSING_INPUT);
    if (strcmp(cmd, "status") == 0) {
        print_arr(net, w, a, tip, 1);
        return 0;
    }
    if (strcmp(cmd, "claim") == 0) {
        uint8_t pre[32], h[32];
        if (argc < 3 || rupx_unhex(argv[2], pre, 32) != 32) return fail(RUPX_ERR_RANGE);
        rupx_sha256(pre, 32, h);
        if (memcmp(h, t.hash, 32) != 0) return fail(RUPX_ERR_EQUALVERIFY); /* wrong secret: do not even try */
        if (!is_mine(w, t.recipient, NULL)) return fail(RUPX_ERR_INVALID_KEY);
        memcpy(me.payload, t.recipient, 32); /* paid to the key it was locked to: our swap key (or, for an old swap, the arrangement key) */
        return spend_alone(w, a, RUPX_PATH_CLAIM, pre, &me);
    }
    if (strcmp(cmd, "refund") == 0) {
        if (!is_mine(w, t.refund, NULL)) return fail(RUPX_ERR_INVALID_KEY);
        memcpy(me.payload, t.refund, 32);
        if (tip + 1 < t.locktime) {
            fprintf(RUPX_OUT, "{\"error\":\"LOCKED\",\"refund_in_blocks\":%u}\n", t.locktime - tip - 1);
            return 1;
        }
        return spend_alone(w, a, RUPX_PATH_REFUND, NULL, &me);
    }
    return fail(RUPX_ERR_BAD_CONFIG);
}

int rupx_cli_arrange(rupx_net net, const char *path, const char *group, int argc, char **argv) {
    rupx_wallet w;
    char pass[256];
    int rc, err;
    if (strcmp(group, "pst") == 0 && argc > 0 && strcmp(argv[0], "show") == 0) { /* no wallet needed */
        static rupx_pst p;
        if (argc < 2 || (err = read_pst(argv[1], &p))) return fail(argc < 2 ? RUPX_ERR_RANGE : err);
        show_pst(net, &p, NULL);
        rupx_pst_free(&p);
        return 0;
    }
    if ((err = rupx_cli_load(&w, path, pass, sizeof pass))) return fail(err);
    if (w.net != net) { rupx_wallet_free(&w); return fail(RUPX_ERR_BAD_CONFIG); }
    rc = strcmp(group, "arrange") == 0 ? cmd_arrange(net, &w, argc, argv)
         : strcmp(group, "pst") == 0   ? cmd_pst(net, &w, argc, argv)
                                       : cmd_swap(net, &w, argc, argv);
    if ((err = rupx_wallet_save(&w, path, pass))) rc = fail(err);
    memzero(pass, sizeof pass);
    rupx_wallet_free(&w);
    return rc;
}
