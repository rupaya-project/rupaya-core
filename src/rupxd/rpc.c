/* Local RPC over a Unix socket. One request per connection: a JSON array of strings, e.g.
 * ["getblockhash","5"], newline-terminated; reply {"result":...} or {"error":"NAME"}.
 * The socket file is created 0600: only the node's own user can control it. */
#define _POSIX_C_SOURCE 200809L
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#ifndef _WIN32 /* Windows 10 has AF_UNIX too: rupx/os.h */
#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <arpa/inet.h>
#include <unistd.h>
#endif

#include "rupx/os.h"

#include "miner.h"
#include "node.h"
#include "auxrpc.h"
#include "light.h"
#include "rupx/error.h"
#include "rupx/silentpay.h"

#define MAX_REQUEST (2 * RUPX_MAX_BLOCK_SIZE + 4096) /* submitblock carries a hex block */
#define MAX_ARGS 8

typedef struct {
    char *buf;
    size_t len, cap;
} sbuf;

static void sb_printf(sbuf *b, const char *fmt, ...) {
    va_list ap;
    int n;
    for (;;) {
        va_start(ap, fmt);
        n = vsnprintf(b->buf + b->len, b->cap - b->len, fmt, ap);
        va_end(ap);
        if (n >= 0 && (size_t)n < b->cap - b->len) {
            b->len += (size_t)n;
            return;
        }
        {
            size_t ncap = b->cap * 2 + (size_t)(n > 0 ? n : 64);
            char *nb = realloc(b->buf, ncap);
            if (!nb) return;
            b->buf = nb;
            b->cap = ncap;
        }
    }
}

static void sb_hex(sbuf *b, const uint8_t *p, size_t n) {
    static const char hx[] = "0123456789abcdef";
    size_t i;
    if (b->cap - b->len < 2 * n + 1) {
        size_t ncap = b->len + 2 * n + 64;
        char *nb = realloc(b->buf, ncap);
        if (!nb) return;
        b->buf = nb;
        b->cap = ncap;
    }
    for (i = 0; i < n; i++) {
        b->buf[b->len++] = hx[p[i] >> 4];
        b->buf[b->len++] = hx[p[i] & 15];
    }
    b->buf[b->len] = '\0';
}

static long unhex(const char *s, uint8_t *out, size_t cap) {
    size_t n = strlen(s), i;
    if (n % 2 || n / 2 > cap) return -1;
    for (i = 0; i < n; i += 2) {
        int hi, lo;
        char c1 = s[i], c2 = s[i + 1];
        hi = c1 >= '0' && c1 <= '9' ? c1 - '0' : c1 >= 'a' && c1 <= 'f' ? c1 - 'a' + 10 : c1 >= 'A' && c1 <= 'F' ? c1 - 'A' + 10 : -1;
        lo = c2 >= '0' && c2 <= '9' ? c2 - '0' : c2 >= 'a' && c2 <= 'f' ? c2 - 'a' + 10 : c2 >= 'A' && c2 <= 'F' ? c2 - 'A' + 10 : -1;
        if (hi < 0 || lo < 0) return -1;
        out[i / 2] = (uint8_t)(hi << 4 | lo);
    }
    return (long)(n / 2);
}

/* Parse ["a","b",...] in place; only \" and \\ escapes. Returns argc or -1. */
static int parse_request(char *s, char **argv) {
    int argc = 0;
    while (*s == ' ') s++;
    if (*s++ != '[') return -1;
    for (;;) {
        char *out;
        while (*s == ' ' || *s == ',') s++;
        if (*s == ']') return argc;
        if (*s++ != '"' || argc == MAX_ARGS) return -1;
        argv[argc++] = out = s;
        while (*s && *s != '"') {
            if (*s == '\\' && (s[1] == '"' || s[1] == '\\')) s++;
            *out++ = *s++;
        }
        if (*s != '"') return -1;
        *out = '\0';
        s++;
    }
}

static void reply_error(sbuf *b, int err) {
    sb_printf(b, "{\"error\":\"%s\"}", rupx_err_name(err));
}

static void m_getinfo(rupx_node *n, sbuf *b) {
    static const char *const names[3] = {"mainnet", "testnet", "regtest"};
    size_t ready = 0, i;
    for (i = 0; i < n->n_peers; i++) ready += n->peers[i].ready != 0;
    rupx_node_entry *best = n->cs.best_header;
    /* A light node's height is its best header chain (it has no blocks to connect). */
    sb_printf(b, "{\"result\":{\"network\":\"%s\",\"light\":%s,\"height\":%u,\"headers\":%u,\"tip\":\"",
              names[n->net], n->light ? "true" : "false", n->light ? rupx_light_height(n) : n->cs.tip_height,
              best ? best->ce.height : 0);
    sb_hex(b, n->light && best ? best->ce.hash : rupx_cs_tip(&n->cs)->ce.hash, 32);
    sb_printf(b, "\",\"peers\":%zu,\"mempool\":%zu,\"utxos\":%llu}}", ready, n->mp.count,
              (unsigned long long)rupx_cs_coin_count(&n->cs));
}

/* getreachability: the router mapping and whether others can connect to this node. "reachable" is
 * true only after a peer with a public address connected in while the mapping held (peers.c). */
static void m_getreachability(rupx_node *n, sbuf *b) {
    static const char *const states[4] = {"off", "trying", "mapped", "failed"};
    char ext[RUPX_ADDR_MAX], gw[16] = "";
    struct in_addr g;
    int adv = rupx_node_advertised(n, ext, sizeof ext);
    size_t in = 0, i;
    for (i = 0; i < n->n_peers; i++) in += n->peers[i].inbound && n->peers[i].ready;
    g.s_addr = n->map.gateway;
    if (n->map.gateway) inet_ntop(AF_INET, &g, gw, sizeof gw);
    rupx_natpmp_external(&n->map, ext, sizeof ext);
    sb_printf(b, "{\"result\":{\"mapping\":\"%s\",\"protocol\":\"%s\",\"gateway\":\"%s\",\"external\":\"%s\","
                 "\"result_code\":%d,\"inbound\":%zu,\"reachable\":%s}}",
              states[n->map.state], n->map.state == RUPX_MAP_MAPPED ? (n->map.pcp ? "pcp" : "natpmp") : "", gw, ext,
              n->map.last_result, in, adv ? "true" : "false");
}

static void m_getblockhash(rupx_node *n, sbuf *b, const char *arg) {
    char *end;
    unsigned long h = strtoul(arg, &end, 10);
    rupx_node_entry *e = *end ? NULL : rupx_cs_at(&n->cs, (uint32_t)h);
    if (!e) {
        reply_error(b, RUPX_ERR_RANGE);
        return;
    }
    sb_printf(b, "{\"result\":\"");
    sb_hex(b, e->ce.hash, 32);
    sb_printf(b, "\"}");
}

static void m_getblock(rupx_node *n, sbuf *b, const char *arg) {
    uint8_t hash[32];
    rupx_node_entry *e;
    size_t len;
    if (unhex(arg, hash, 32) != 32 || !(e = rupx_cs_find(&n->cs, hash)) ||
        rupx_cs_read_block(&n->cs, e, n->rx, RUPX_MAX_BLOCK_SIZE, &len) != RUPX_OK) {
        reply_error(b, RUPX_ERR_MISSING_INPUT);
        return;
    }
    sb_printf(b, "{\"result\":\"");
    sb_hex(b, n->rx, len);
    sb_printf(b, "\"}");
}

static void m_sendrawtransaction(rupx_node *n, sbuf *b, const char *arg) {
    uint8_t txid[32];
    long len = unhex(arg, n->rx, RUPX_MAX_TX_SIZE);
    int err;
    if (len < 0) {
        reply_error(b, RUPX_ERR_BAD_CONFIG);
        return;
    }
    if (n->light) { /* no UTXO set to check it against: pass it to FULL peers, which will */
        static rupx_txin in[RUPX_MAX_TX_IO];
        static rupx_txout out[RUPX_MAX_TX_IO];
        rupx_tx tx;
        size_t i, sent = 0;
        if ((err = rupx_tx_parse(&tx, n->rx, (size_t)len, in, RUPX_MAX_TX_IO, out, RUPX_MAX_TX_IO))) {
            reply_error(b, err);
            return;
        }
        rupx_txid(&tx, txid);
        for (i = 0; i < n->n_peers; i++)
            if (n->peers[i].ready && (n->peers[i].services & RUPX_SERVICE_FULL) && rupx_node_is_live(n, &n->peers[i]))
                sent += rupx_node_send(n, &n->peers[i], RUPX_MSG_TX, n->rx, (size_t)len) == RUPX_OK;
        if (!sent) {
            reply_error(b, RUPX_ERR_IO);
            return;
        }
    } else if ((err = rupx_mempool_accept(&n->mp, n->rx, (size_t)len, txid))) {
        reply_error(b, err);
        return;
    } else {
        rupx_node_relay_inv(n, NULL, 1, txid);
    }
    sb_printf(b, "{\"result\":\"");
    sb_hex(b, txid, 32);
    sb_printf(b, "\"}");
}

/* getmerkleproof <txid> <from height> (FULL node): the §6.4 PROOF payload, for apps that verify
 * against their own headers. */
static void m_getmerkleproof(rupx_node *n, sbuf *b, const char *txhex, const char *from) {
    uint8_t txid[32], *out;
    size_t len;
    int found;
    if (n->light || unhex(txhex, txid, 32) != 32) {
        reply_error(b, n->light ? RUPX_ERR_BAD_CONFIG : RUPX_ERR_RANGE);
        return;
    }
    if (rupx_light_build_proof(n, txid, (uint32_t)strtoul(from, NULL, 10), &out, &len, &found) != RUPX_OK) {
        reply_error(b, RUPX_ERR_IO);
        return;
    }
    if (!found) {
        reply_error(b, RUPX_ERR_MISSING_INPUT);
    } else {
        sb_printf(b, "{\"result\":\"");
        sb_hex(b, out, len);
        sb_printf(b, "\"}");
    }
    free(out);
}

/* verifytx <txid> <from height> (light node): proved yet? Asks FULL peers if not; call again. */
static void m_verifytx(rupx_node *n, sbuf *b, const char *txhex, const char *from) {
    uint8_t txid[32];
    rupx_proof_req *q;
    if (!n->light || unhex(txhex, txid, 32) != 32) {
        reply_error(b, !n->light ? RUPX_ERR_BAD_CONFIG : RUPX_ERR_RANGE);
        return;
    }
    q = rupx_light_request(n, txid, (uint32_t)strtoul(from, NULL, 10));
    if (q->status == RUPX_PROOF_VERIFIED) {
        sb_printf(b, "{\"result\":{\"verified\":true,\"height\":%u,\"confirmations\":%u,\"block\":\"", q->height,
                  rupx_light_height(n) - q->height + 1);
        sb_hex(b, q->block_hash, 32);
        sb_printf(b, "\"}}");
    } else {
        sb_printf(b, "{\"result\":{\"verified\":false,\"peers_asked\":%u,\"not_found\":%u}}", q->asked, q->not_found);
    }
}

/* createauxblock <payout key hex>: a template for merge-mining pools (§5.5). */
static void m_createauxblock(rupx_node *n, sbuf *b, const char *arg) {
    uint8_t payout[32], aux[32];
    uint32_t target, height;
    int err;
    if (unhex(arg, payout, 32) != 32) {
        reply_error(b, RUPX_ERR_BAD_CONFIG);
        return;
    }
    if ((err = rupx_aux_create(n, payout, aux, &target, &height))) {
        reply_error(b, err);
        return;
    }
    sb_printf(b, "{\"result\":{\"aux_hash\":\"");
    sb_hex(b, aux, 32);
    sb_printf(b, "\",\"chain_id\":\"");
    sb_hex(b, rupx_cs_at(&n->cs, 0)->ce.hash, 32);
    sb_printf(b, "\",\"target\":\"%08x\",\"height\":%u}}", target, height);
}

/* submitauxblock <aux_hash> <Monero block blob hex> <aux path hex, or -> <seed hash hex> */
static void m_submitauxblock(rupx_node *n, sbuf *b, const char *aux_hex, const char *blob_hex, const char *path_hex,
                             const char *seed_hex) {
    uint8_t aux[32], seed[32], path[8][32];
    long blen, plen = 0;
    int err;
    if (unhex(aux_hex, aux, 32) != 32 || unhex(seed_hex, seed, 32) != 32 ||
        (strcmp(path_hex, "-") != 0 && ((plen = unhex(path_hex, path[0], sizeof path)) < 0 || plen % 32)) ||
        (blen = unhex(blob_hex, n->rx, RUPX_MAX_BLOCK_SIZE)) < 0) {
        reply_error(b, RUPX_ERR_BAD_CONFIG);
        return;
    }
    if ((err = rupx_aux_submit(n, aux, n->rx, (size_t)blen, (const uint8_t(*)[32])path, (size_t)(plen / 32), seed))) {
        reply_error(b, err);
        return;
    }
    sb_printf(b, "{\"result\":{\"height\":%u,\"tip\":\"", n->cs.tip_height);
    sb_hex(b, rupx_cs_tip(&n->cs)->ce.hash, 32);
    sb_printf(b, "\"}}");
}

static void m_getrawmempool(rupx_node *n, sbuf *b) {
    rupx_mp_entry *e;
    sb_printf(b, "{\"result\":[");
    for (e = n->mp.head; e; e = e->next) {
        sb_printf(b, "%s\"", e == n->mp.head ? "" : ",");
        sb_hex(b, e->txid, 32);
        sb_printf(b, "\"");
    }
    sb_printf(b, "]}");
}

static void m_getblocktemplate(rupx_node *n, sbuf *b, const char *arg) {
    uint8_t payout[32], seed[32];
    const uint8_t **txs = NULL;
    size_t *lens = NULL, count = 0, total = 0, len;
    uint64_t fees = 0;
    rupx_mp_entry *e;
    int err;
    if (unhex(arg, payout, 32) != 32) {
        reply_error(b, RUPX_ERR_BAD_CONFIG);
        return;
    }
    txs = malloc((n->mp.count + 1) * sizeof *txs);
    lens = malloc((n->mp.count + 1) * sizeof *lens);
    if (!txs || !lens) goto oom;
    /* Arrival order keeps parents before children; stop at the first that would overflow. */
    for (e = n->mp.head; e; e = e->next) {
        if (total + e->len > RUPX_MAX_BLOCK_SIZE - 4096) break;
        txs[count] = e->raw;
        lens[count++] = e->len;
        total += e->len;
        fees += e->fee;
    }
    if ((err = rupx_template_build(&n->cs, payout, txs, lens, count, fees, n->rx, RUPX_MAX_BLOCK_SIZE, &len))) {
        reply_error(b, err);
        goto done;
    }
    rupx_cs_seed_key(rupx_cs_tip(&n->cs), n->cs.tip_height + 1, seed);
    sb_printf(b, "{\"result\":{\"height\":%u,\"txs\":%zu,\"fees\":%llu,\"seed\":\"", n->cs.tip_height + 1, count,
              (unsigned long long)fees);
    sb_hex(b, seed, 32);
    sb_printf(b, "\",\"block\":\"");
    sb_hex(b, n->rx, len);
    sb_printf(b, "\"}}");
    goto done;
oom:
    reply_error(b, RUPX_ERR_IO);
done:
    free(txs);
    free(lens);
}

static void m_submitblock(rupx_node *n, sbuf *b, const char *arg) {
    rupx_node_entry *e, *old = rupx_cs_tip(&n->cs);
    long len = unhex(arg, n->rx, RUPX_MAX_BLOCK_SIZE);
    int err;
    if (len < 0) {
        reply_error(b, RUPX_ERR_BAD_CONFIG);
        return;
    }
    if ((err = rupx_cs_accept_block(&n->cs, n->rx, (size_t)len, &e))) {
        reply_error(b, err);
        return;
    }
    if (rupx_cs_tip(&n->cs) != old) rupx_node_relay_inv(n, NULL, 2, rupx_cs_tip(&n->cs)->ce.hash);
    sb_printf(b, "{\"result\":{\"height\":%u,\"tip\":\"", n->cs.tip_height);
    sb_hex(b, rupx_cs_tip(&n->cs)->ce.hash, 32);
    sb_printf(b, "\"}}");
}

static void tweak_json(sbuf *b, int first, const uint8_t txid[32], const uint8_t tweak[33]) {
    sb_printf(b, "%s{\"txid\":\"", first ? "" : ",");
    sb_hex(b, txid, 32);
    sb_printf(b, "\",\"tweak\":\"");
    sb_hex(b, tweak, 33);
    sb_printf(b, "\"}");
}

static void m_gettweaks(rupx_node *n, sbuf *b, const char *arg) {
    char *end;
    unsigned long h = strtoul(arg, &end, 10);
    rupx_node_entry *e = *end ? NULL : rupx_cs_at(&n->cs, (uint32_t)h);
    uint8_t *recs;
    size_t len, i;
    if (!e || rupx_cs_get_tweaks(&n->cs, e, &recs, &len) != RUPX_OK) {
        if (e && e->ce.height == 0) { sb_printf(b, "{\"result\":[]}"); return; } /* genesis: none */
        reply_error(b, RUPX_ERR_RANGE);
        return;
    }
    sb_printf(b, "{\"result\":[");
    for (i = 0; i + 65 <= len; i += 65) tweak_json(b, i == 0, recs + i, recs + i + 32);
    sb_printf(b, "]}");
    free(recs);
}

static void m_getmempooltweaks(rupx_node *n, sbuf *b) {
    static rupx_txin in[RUPX_MAX_TX_IO];
    static rupx_txout out[RUPX_MAX_TX_IO];
    static uint8_t ops[RUPX_MAX_TX_IO][36], keys[64][32];
    rupx_mp_entry *e;
    int first = 1;
    sb_printf(b, "{\"result\":[");
    for (e = n->mp.head; e; e = e->next) {
        rupx_tx tx;
        size_t i, nk = 0;
        uint8_t ih[32], tweak[33];
        if (rupx_tx_parse(&tx, e->raw, e->len, in, RUPX_MAX_TX_IO, out, RUPX_MAX_TX_IO)) continue;
        for (i = 0; i < tx.n_in; i++) {
            rupx_coin c;
            memcpy(ops[i], tx.in[i].prev_txid, 32);
            ops[i][32] = (uint8_t)tx.in[i].prev_index; ops[i][33] = (uint8_t)(tx.in[i].prev_index >> 8);
            ops[i][34] = (uint8_t)(tx.in[i].prev_index >> 16); ops[i][35] = (uint8_t)(tx.in[i].prev_index >> 24);
            if (rupx_mempool_get_coin(&n->mp, tx.in[i].prev_txid, tx.in[i].prev_index, &c) && c.type == RUPX_PAY_KEY &&
                nk < 64)
                memcpy(keys[nk++], c.payload, 32);
        }
        if (rupx_sp_tweak((const uint8_t(*)[36])ops, tx.n_in, (const uint8_t(*)[32])keys, nk, ih, tweak) != RUPX_OK)
            continue;
        tweak_json(b, first, e->txid, tweak);
        first = 0;
    }
    sb_printf(b, "]}");
}

static void m_getpeerinfo(rupx_node *n, sbuf *b) {
    size_t i;
    sb_printf(b, "{\"result\":[");
    for (i = 0; i < n->n_peers; i++)
        sb_printf(b, "%s{\"addr\":\"%s\",\"ready\":%d,\"height\":%u,\"score\":%d,\"banned\":%d}", i ? "," : "",
                  n->peers[i].addr, n->peers[i].ready, n->peers[i].height, n->peers[i].score,
                  n->peers[i].banned_until > n->now());
    sb_printf(b, "]}");
}

/* --- Calls for swap apps (BasicSwap) that follow coins they hold no wallet for. There is no
 * transaction index: the caller names the height to start from, and one call reads at most
 * RUPX_SCAN_MAX blocks (about 14 days at 2 minutes), which bounds the work it can ask for. */
#define RUPX_SCAN_MAX 10000
#define RUPX_FIND_MAX 100

static int parse_u32(const char *s, uint32_t *v) {
    char *end;
    unsigned long x;
    if (!*s || *s == '-') return 0;
    x = strtoul(s, &end, 10);
    if (*end || x > 0xffffffffUL) return 0;
    *v = (uint32_t)x;
    return 1;
}

/* gettxout <txid> <index>: an unspent output from the chain, or from a pooled transaction
 * (confirmations 0); null when spent in the chain or never made. */
static void m_gettxout(rupx_node *n, sbuf *b, const char *txhex, const char *idx) {
    uint8_t txid[32];
    uint32_t i;
    rupx_coin c;
    int chain;
    if (n->light) { reply_error(b, RUPX_ERR_BAD_CONFIG); return; }
    if (unhex(txhex, txid, 32) != 32 || !parse_u32(idx, &i)) { reply_error(b, RUPX_ERR_RANGE); return; }
    if (!(chain = rupx_cs_get_coin(&n->cs, txid, i, &c)) && !rupx_mempool_get_coin(&n->mp, txid, i, &c)) {
        sb_printf(b, "{\"result\":null}");
        return;
    }
    sb_printf(b, "{\"result\":{\"amount\":%llu,\"type\":%u,\"payload\":\"", (unsigned long long)c.amount, c.type);
    sb_hex(b, c.payload, c.payload_len);
    if (chain) sb_printf(b, "\",\"height\":%u,\"confirmations\":%u", c.height, n->cs.tip_height - c.height + 1);
    else sb_printf(b, "\",\"confirmations\":0");
    sb_printf(b, ",\"coinbase\":%s}}", c.is_coinbase ? "true" : "false");
}

/* getrawtransaction <txid> <from height>: from the pool, or the first RUPX_SCAN_MAX blocks from there. */
static void m_getrawtransaction(rupx_node *n, sbuf *b, const char *txhex, const char *from) {
    uint8_t txid[32], id[32];
    uint32_t h, last;
    rupx_mp_entry *m;
    size_t i;
    if (n->light) { reply_error(b, RUPX_ERR_BAD_CONFIG); return; }
    if (unhex(txhex, txid, 32) != 32 || !parse_u32(from, &h)) { reply_error(b, RUPX_ERR_RANGE); return; }
    if ((m = rupx_mempool_find(&n->mp, txid))) {
        sb_printf(b, "{\"result\":{\"hex\":\"");
        sb_hex(b, m->raw, m->len);
        sb_printf(b, "\",\"confirmations\":0}}");
        return;
    }
    if (h > n->cs.tip_height) { reply_error(b, RUPX_ERR_RANGE); return; }
    last = n->cs.tip_height - h >= RUPX_SCAN_MAX ? h + RUPX_SCAN_MAX - 1 : n->cs.tip_height;
    for (; h <= last; h++) {
        rupx_node_entry *e = rupx_cs_at(&n->cs, h);
        rupx_block blk;
        if (!e || rupx_cs_load_block(&n->cs, e, &blk) != RUPX_OK) continue;
        for (i = 0; i < blk.n_tx; i++) {
            rupx_txid(&blk.txs[i], id);
            if (memcmp(id, txid, 32) != 0) continue;
            sb_printf(b, "{\"result\":{\"hex\":\"");
            sb_hex(b, blk.txs[i].raw, blk.txs[i].len);
            sb_printf(b, "\",\"height\":%u,\"confirmations\":%u,\"block\":\"", h, n->cs.tip_height - h + 1);
            sb_hex(b, e->ce.hash, 32);
            sb_printf(b, "\"}}");
            return;
        }
    }
    reply_error(b, RUPX_ERR_MISSING_INPUT);
}

typedef struct {
    uint8_t txid[32];
    uint32_t index, height; /* height 0: in the pool (genesis outputs are never spendable) */
    uint64_t amount;
    sbuf spend;             /* JSON of the spending input, empty while unspent */
} found_out;

/* Record the outputs of tx paying (type, payload), and the inputs of tx spending one found earlier. */
static int find_in_tx(rupx_node *n, const rupx_tx *tx, uint32_t height, uint8_t type, const uint8_t payload[32],
                      found_out *f, size_t *nf) {
    uint8_t id[32];
    size_t i, k, j;
    rupx_txid(tx, id);
    for (i = 0; !tx->is_coinbase && i < tx->n_in; i++)
        for (k = 0; k < *nf; k++) {
            sbuf *s = &f[k].spend;
            if (s->len || f[k].index != tx->in[i].prev_index || memcmp(f[k].txid, tx->in[i].prev_txid, 32) != 0) continue;
            sb_printf(s, "{\"txid\":\"");
            sb_hex(s, id, 32);
            if (height) sb_printf(s, "\",\"input\":%zu,\"height\":%u,\"confirmations\":%u,\"witness\":[", i, height,
                                  n->cs.tip_height - height + 1);
            else sb_printf(s, "\",\"input\":%zu,\"confirmations\":0,\"witness\":[", i);
            for (j = 0; j < tx->in[i].n_items; j++) { /* a claim's preimage is item 1 */
                const uint8_t *item;
                size_t len;
                if (rupx_tx_witness_item(tx, i, (uint32_t)j, &item, &len) != RUPX_OK) break;
                sb_printf(s, "%s\"", j ? "," : "");
                sb_hex(s, item, len);
                sb_printf(s, "\"");
            }
            sb_printf(s, "]}");
            if (!s->buf) return RUPX_ERR_IO;
        }
    for (i = 0; i < tx->n_out; i++) {
        if (tx->out[i].type != type || memcmp(tx->out[i].payload, payload, 32) != 0) continue;
        if (*nf == RUPX_FIND_MAX) return RUPX_ERR_BUFFER_FULL; /* never a silently short list */
        memset(&f[*nf], 0, sizeof f[*nf]);
        memcpy(f[*nf].txid, id, 32);
        f[*nf].index = (uint32_t)i;
        f[*nf].height = height;
        f[*nf].amount = tx->out[i].amount;
        if (!(f[*nf].spend.buf = malloc(f[*nf].spend.cap = 256))) return RUPX_ERR_IO;
        (*nf)++;
    }
    return RUPX_OK;
}

/* findoutputs <type> <payload hex> <from height>: every output paying that key or script hash
 * from that height on, pool included, each with the input that spent it (and its witness, which
 * holds a claim's preimage) or null. Refused when the chain is longer than one scan reads. */
static void m_findoutputs(rupx_node *n, sbuf *b, const char *type_s, const char *payload_hex, const char *from) {
    static rupx_txin in[RUPX_MAX_TX_IO];
    static rupx_txout outs[RUPX_MAX_TX_IO];
    found_out *f;
    size_t nf = 0, i;
    uint8_t payload[32];
    uint32_t type, h;
    rupx_mp_entry *m;
    int err = RUPX_OK;
    if (n->light) { reply_error(b, RUPX_ERR_BAD_CONFIG); return; }
    if (!parse_u32(type_s, &type) || (type != RUPX_PAY_KEY && type != RUPX_PAY_SCRIPT && type != RUPX_PAY_PQ) ||
        unhex(payload_hex, payload, 32) != 32 || !parse_u32(from, &h) || h > n->cs.tip_height ||
        n->cs.tip_height - h >= RUPX_SCAN_MAX) {
        reply_error(b, RUPX_ERR_RANGE);
        return;
    }
    if (h == 0) h = 1; /* height 0 marks pooled outputs; genesis pays nothing spendable */
    if (!(f = malloc(RUPX_FIND_MAX * sizeof *f))) { reply_error(b, RUPX_ERR_IO); return; }
    for (; h <= n->cs.tip_height && !err; h++) {
        rupx_node_entry *e = rupx_cs_at(&n->cs, h);
        rupx_block blk;
        if (!e || rupx_cs_load_block(&n->cs, e, &blk) != RUPX_OK) { err = RUPX_ERR_IO; break; }
        for (i = 0; i < blk.n_tx && !err; i++) err = find_in_tx(n, &blk.txs[i], h, (uint8_t)type, payload, f, &nf);
    }
    for (m = n->mp.head; m && !err; m = m->next) { /* arrival order: a parent before the child spending it */
        rupx_tx tx;
        if (rupx_tx_parse(&tx, m->raw, m->len, in, RUPX_MAX_TX_IO, outs, RUPX_MAX_TX_IO) == RUPX_OK)
            err = find_in_tx(n, &tx, 0, (uint8_t)type, payload, f, &nf);
    }
    if (err) reply_error(b, err);
    else {
        sb_printf(b, "{\"result\":[");
        for (i = 0; i < nf; i++) {
            sb_printf(b, "%s{\"txid\":\"", i ? "," : "");
            sb_hex(b, f[i].txid, 32);
            sb_printf(b, "\",\"index\":%u,\"amount\":%llu,", f[i].index, (unsigned long long)f[i].amount);
            if (f[i].height) sb_printf(b, "\"height\":%u,\"confirmations\":%u,", f[i].height, n->cs.tip_height - f[i].height + 1);
            else sb_printf(b, "\"confirmations\":0,");
            sb_printf(b, "\"spent_by\":%s}", f[i].spend.len ? f[i].spend.buf : "null");
        }
        sb_printf(b, "]}");
    }
    for (i = 0; i < nf; i++) free(f[i].spend.buf);
    free(f);
}

/* estimatefee: paisa per byte. Blocks are not full yet, so the relay floor confirms in the next block. */
static void m_estimatefee(sbuf *b) { sb_printf(b, "{\"result\":{\"feerate\":%u}}", RUPX_MIN_RELAY_FEERATE); }

static void dispatch(rupx_node *n, int argc, char **argv, sbuf *b) {
    const char *m = argc > 0 ? argv[0] : "";
#define NEED(k) if (argc != (k) + 1) { reply_error(b, RUPX_ERR_BAD_CONFIG); return; }
    if (strcmp(m, "getinfo") == 0) { NEED(0); m_getinfo(n, b); }
    else if (strcmp(m, "getbestblockhash") == 0) {
        NEED(0);
        sb_printf(b, "{\"result\":\"");
        sb_hex(b, rupx_cs_tip(&n->cs)->ce.hash, 32);
        sb_printf(b, "\"}");
    }
    else if (strcmp(m, "getblockhash") == 0) { NEED(1); m_getblockhash(n, b, argv[1]); }
    else if (strcmp(m, "getblock") == 0) { NEED(1); m_getblock(n, b, argv[1]); }
    else if (strcmp(m, "sendrawtransaction") == 0) { NEED(1); m_sendrawtransaction(n, b, argv[1]); }
    else if (strcmp(m, "getrawmempool") == 0) { NEED(0); m_getrawmempool(n, b); }
    else if (strcmp(m, "getmerkleproof") == 0) { NEED(2); m_getmerkleproof(n, b, argv[1], argv[2]); }
    else if (strcmp(m, "verifytx") == 0) { NEED(2); m_verifytx(n, b, argv[1], argv[2]); }
    else if (strcmp(m, "createauxblock") == 0) { NEED(1); m_createauxblock(n, b, argv[1]); }
    else if (strcmp(m, "submitauxblock") == 0) { NEED(4); m_submitauxblock(n, b, argv[1], argv[2], argv[3], argv[4]); }
    else if (strcmp(m, "getblocktemplate") == 0) { NEED(1); m_getblocktemplate(n, b, argv[1]); }
    else if (strcmp(m, "submitblock") == 0) { NEED(1); m_submitblock(n, b, argv[1]); }
    else if (strcmp(m, "getpeerinfo") == 0) { NEED(0); m_getpeerinfo(n, b); }
    else if (strcmp(m, "getreachability") == 0) { NEED(0); m_getreachability(n, b); }
    else if (strcmp(m, "gettweaks") == 0) { NEED(1); m_gettweaks(n, b, argv[1]); }
    else if (strcmp(m, "getmempooltweaks") == 0) { NEED(0); m_getmempooltweaks(n, b); }
    else if (strcmp(m, "gettxout") == 0) { NEED(2); m_gettxout(n, b, argv[1], argv[2]); }
    else if (strcmp(m, "getrawtransaction") == 0) { NEED(2); m_getrawtransaction(n, b, argv[1], argv[2]); }
    else if (strcmp(m, "findoutputs") == 0) { NEED(3); m_findoutputs(n, b, argv[1], argv[2], argv[3]); }
    else if (strcmp(m, "estimatefee") == 0) { NEED(0); m_estimatefee(b); }
    else if (strcmp(m, "addnode") == 0) {
        NEED(1);
        if (rupx_node_connect(n, argv[1]) == RUPX_OK) sb_printf(b, "{\"result\":\"connecting\"}");
        else reply_error(b, RUPX_ERR_IO);
    }
    else if (strcmp(m, "stop") == 0) { NEED(0); n->stop = 1; sb_printf(b, "{\"result\":\"stopping\"}"); }
    else sb_printf(b, "{\"error\":\"UNKNOWN_METHOD\"}");
#undef NEED
}

int rupx_rpc_open(rupx_node *n, const char *path) {
    struct sockaddr_un a;
    if (strlen(path) >= sizeof a.sun_path) {
        fprintf(stderr, "rupxd: RPC socket path is %zu characters; this system allows %zu. Use a shorter -datadir.\n",
                strlen(path), sizeof a.sun_path - 1);
        return RUPX_ERR_BAD_CONFIG;
    }
    snprintf(n->rpc_path, sizeof n->rpc_path, "%s", path);
    unlink(path);
    rupx_os_net_init();
    if ((n->rpc_fd = socket(AF_UNIX, SOCK_STREAM, 0)) < 0) return RUPX_ERR_IO;
    memset(&a, 0, sizeof a);
    a.sun_family = AF_UNIX;
    memcpy(a.sun_path, path, strlen(path) + 1);
    rupx_unix_path(a.sun_path);
    {
        mode_t old = umask(0177); /* socket file 0600 (sockets start at 0777): local user only */
        int rc = bind(n->rpc_fd, (struct sockaddr *)&a, sizeof a);
        umask(old);
        if (rc != 0 || listen(n->rpc_fd, 8) != 0) return RUPX_ERR_IO;
    }
    rupx_sock_nonblock(n->rpc_fd, 1);
    return RUPX_OK;
}

int rupx_rpc_step(rupx_node *n) {
    int fd = accept(n->rpc_fd, NULL, NULL), argc;
    char *req, *argv[MAX_ARGS];
    size_t len = 0;
    sbuf out = {NULL, 0, 0};
    if (fd < 0) return 0;
    if (!(req = malloc(MAX_REQUEST + 1))) {
        rupx_sock_close(fd);
        return 0;
    }
    /* Read one line (2 s budget so a stuck client cannot stall the node for long). */
    for (;;) {
        struct pollfd p;
        ssize_t r;
        p.fd = fd;
        p.events = POLLIN;
        if (len == MAX_REQUEST || poll(&p, 1, 2000) != 1) break;
        if ((r = rupx_sock_read(fd, req + len, MAX_REQUEST - len)) <= 0) break;
        len += (size_t)r;
        if (memchr(req + len - (size_t)r, '\n', (size_t)r)) break;
    }
    req[len] = '\0';
    out.cap = 256;
    out.buf = malloc(out.cap);
    if (out.buf) {
        out.buf[0] = '\0';
        if ((argc = parse_request(req, argv)) < 0)
            sb_printf(&out, "{\"error\":\"BAD_REQUEST\"}");
        else
            dispatch(n, argc, argv, &out);
        sb_printf(&out, "\n");
        {
            size_t done = 0;
            while (done < out.len) {
                ssize_t w = rupx_sock_write(fd, out.buf + done, out.len - done);
                if (w < 0 && rupx_sock_intr()) continue;
                if (w < 0 && rupx_sock_again()) { /* accepted sockets inherit O_NONBLOCK (BSD/macOS) */
                    struct pollfd pw;
                    int pr;
                    pw.fd = fd;
                    pw.events = POLLOUT;
                    while ((pr = poll(&pw, 1, 2000)) < 0 && rupx_sock_intr()) {}
                    if (pr == 1) continue;
                }
                if (w <= 0) break;
                done += (size_t)w;
            }
        }
    }
    free(out.buf);
    free(req);
    rupx_sock_close(fd);
    return 1;
}

void rupx_rpc_close(rupx_node *n) {
    if (n->rpc_fd >= 0) {
        rupx_sock_close(n->rpc_fd);
        unlink(n->rpc_path);
    }
    n->rpc_fd = -1;
}
