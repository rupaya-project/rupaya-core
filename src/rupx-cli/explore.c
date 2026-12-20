/* `rupx-cli explore [<height> | <block hash> | <txid>]`: a block explorer over this computer's own node.
 * No server and no index: blocks come from getblock and are decoded here. JSON lines out:
 *   no argument   the newest 12 blocks, one {"height","hash","time","txs","size"} per line
 *   a block       {"height","hash","prev","time","size","txs"} then one line per transaction:
 *                 {"txid","size","coinbase","inputs","outputs":[{"type","amount","to"}]}
 *   a txid        the block that holds it, with "match":"<txid>" on the block line; only the last
 *                 10000 blocks are searched (the node's getrawtransaction window), and the mempool. */
#include <stdlib.h>
#include <string.h>

#include "json.h"
#include "keys.h"
#include "mine.h"
#include "rupx/block.h"
#include "rupx/tx.h"

#define EX_TXS 16384
#define EX_IO 65536
#define EX_RECENT 12
#define EX_WINDOW 10000u

static char *call(const char *a0, const char *a1, const char *a2) {
    const char *a[3] = {a0, a1, a2};
    return rupx_cli_call(a2 ? 3 : a1 ? 2 : 1, a);
}

static char *result_of(char *reply) { /* the "result" string of a reply, freeing the reply */
    char *s = reply ? rupx_json_str(reply, "result", NULL) : NULL;
    free(reply);
    return s;
}

static int is_hex64(const char *s) {
    size_t i;
    for (i = 0; s[i]; i++)
        if (!((s[i] >= '0' && s[i] <= '9') || (s[i] >= 'a' && s[i] <= 'f'))) return 0;
    return i == 64;
}

static void print_amount(uint64_t paisa) {
    fprintf(RUPX_OUT, "\"%llu.%08llu\"", (unsigned long long)(paisa / 100000000u), (unsigned long long)(paisa % 100000000u));
}

static void print_tx(rupx_net net, const rupx_tx *tx) {
    static const char *const types[] = {"key", "script", "data", "savings"};
    uint8_t id[32];
    char hex[129], addr[RUPX_ADDRESS_MAX];
    size_t k;
    rupx_txid(tx, id);
    rupx_tohex(id, 32, hex);
    fprintf(RUPX_OUT, "{\"txid\":\"%s\",\"size\":%zu,\"coinbase\":%s,\"inputs\":%zu,\"outputs\":[", hex, tx->len,
            tx->is_coinbase ? "true" : "false", tx->is_coinbase ? (size_t)0 : tx->n_in);
    for (k = 0; k < tx->n_out; k++) {
        const rupx_txout *o = &tx->out[k];
        addr[0] = 0;
        if (o->type == RUPX_PAY_KEY && o->payload_len == 32) rupx_keyaddr_encode(net, o->payload, addr, sizeof addr);
        else if (o->type == RUPX_PAY_PQ && o->payload_len == 32) rupx_pqaddr_encode(net, o->payload, addr, sizeof addr);
        else if (o->type == RUPX_PAY_SCRIPT && o->payload_len == 32) rupx_tohex(o->payload, 32, addr);
        fprintf(RUPX_OUT, "%s{\"type\":\"%s\",\"amount\":", k ? "," : "", o->type < 4 ? types[o->type] : "unknown");
        print_amount(o->amount);
        fprintf(RUPX_OUT, ",\"to\":\"%s\"}", addr);
    }
    fprintf(RUPX_OUT, "]}\n");
}

/* Fetch and decode one block. *b points into *raw (caller frees) and the pools. */
static int load_block(const char *hash, uint8_t **raw, rupx_block *b, rupx_tx *txs, rupx_txin *in, rupx_txout *out) {
    char *hex = result_of(call("getblock", hash, NULL));
    long len;
    *raw = NULL;
    if (!hex) return RUPX_ERR_MISSING_INPUT;
    *raw = malloc(strlen(hex) / 2 + 1);
    len = *raw ? rupx_unhex(hex, *raw, strlen(hex) / 2) : -1;
    free(hex);
    if (len <= 0) return RUPX_ERR_IO;
    return rupx_block_parse(b, *raw, (size_t)len, txs, EX_TXS, in, EX_IO, out, EX_IO);
}

static uint32_t height_of(const rupx_block *b) { /* §4.4: the coinbase's prev_index is the block height */
    return b->n_tx && b->txs[0].n_in ? b->txs[0].in[0].prev_index : 0;
}

static int print_block(rupx_net net, const char *hash, const char *match, int with_txs,
                       rupx_tx *txs, rupx_txin *in, rupx_txout *out) {
    rupx_block b;
    uint8_t *raw;
    char prev[65];
    size_t i;
    int err = load_block(hash, &raw, &b, txs, in, out);
    if (!err) {
        rupx_tohex(b.header.prev_hash, 32, prev);
        fprintf(RUPX_OUT, "{\"height\":%u,\"hash\":\"%s\",\"time\":%llu,\"txs\":%zu,\"size\":%zu", height_of(&b), hash,
                (unsigned long long)b.header.timestamp, b.n_tx, b.len);
        if (with_txs) fprintf(RUPX_OUT, ",\"prev\":\"%s\"", prev);
        if (match) fprintf(RUPX_OUT, ",\"match\":\"%s\"", match);
        fprintf(RUPX_OUT, "}\n");
        for (i = 0; with_txs && i < b.n_tx; i++) print_tx(net, &b.txs[i]);
    }
    free(raw);
    return err;
}

int rupx_cli_explore(rupx_net net, int argc, char **argv) {
    rupx_tx *txs = malloc(EX_TXS * sizeof *txs);
    rupx_txin *in = malloc(EX_IO * sizeof *in);
    rupx_txout *out = malloc(EX_IO * sizeof *out);
    char *reply = NULL, *hash = NULL, num[24];
    uint64_t tip = 0, h;
    int err = RUPX_ERR_IO;
    if (!txs || !in || !out || !(reply = call("getinfo", NULL, NULL)) || !rupx_json_uint(reply, "height", &tip)) goto done;
    if (argc < 1) { /* the newest blocks */
        for (h = tip + 1; h-- > 0 && tip - h < EX_RECENT;) {
            snprintf(num, sizeof num, "%llu", (unsigned long long)h);
            if (!(hash = result_of(call("getblockhash", num, NULL)))) goto done;
            if ((err = print_block(net, hash, NULL, 0, txs, in, out))) goto done;
            free(hash);
            hash = NULL;
        }
        err = RUPX_OK;
    } else if (!is_hex64(argv[0])) { /* a height */
        char *end;
        h = strtoull(argv[0], &end, 10);
        err = RUPX_ERR_RANGE;
        if (*end || end == argv[0] || h > tip || !(hash = result_of(call("getblockhash", argv[0], NULL)))) goto done;
        err = print_block(net, hash, NULL, 1, txs, in, out);
    } else if (!(err = print_block(net, argv[0], NULL, 1, txs, in, out))) { /* a block hash */
    } else { /* a transaction: the node finds it in the mempool or in the last EX_WINDOW blocks */
        char *r;
        snprintf(num, sizeof num, "%llu", (unsigned long long)(tip >= EX_WINDOW ? tip - EX_WINDOW + 1 : 0));
        r = call("getrawtransaction", argv[0], num);
        hash = r ? rupx_json_str(r, "block", NULL) : NULL;
        if (hash) err = print_block(net, hash, argv[0], 1, txs, in, out);
        else if (r && strstr(r, "\"confirmations\":0")) { /* waiting in the mempool: the transaction alone */
            char *hex = rupx_json_str(r, "hex", NULL);
            uint8_t *raw = hex ? malloc(strlen(hex) / 2 + 1) : NULL;
            long len = raw ? rupx_unhex(hex, raw, strlen(hex) / 2) : -1;
            rupx_tx tx;
            err = len > 0 ? rupx_tx_parse(&tx, raw, (size_t)len, in, EX_IO, out, EX_IO) : RUPX_ERR_IO;
            if (!err) { fprintf(RUPX_OUT, "{\"mempool\":true}\n"); print_tx(net, &tx); }
            free(hex);
            free(raw);
        } else err = RUPX_ERR_MISSING_INPUT;
        free(r);
    }
done:
    if (err) fprintf(RUPX_OUT, "{\"error\":\"%s\"}\n", rupx_err_name(err));
    free(reply);
    free(hash);
    free(txs);
    free(in);
    free(out);
    return err ? 1 : 0;
}
