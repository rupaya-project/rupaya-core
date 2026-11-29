/* Build or verify a genesis block (T074, constitution Principle III).
 *
 *   make_genesis --headline "<launch-day public headline>" --time <unix seconds> [--pow-limit 0x1f00ffff]
 *   make_genesis --verify <genesis block hex> --headline "<headline>"
 *
 * The coinbase's only non-commitment output is NULL_DATA "RUPX/genesis:" || SHA-256(headline):
 * proof that the block was made no earlier than the headline existed, and zero spendable coins
 * (no pre-mine). Output is one JSON object. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "genesis.h"
#include "rupx/block.h"
#include "rupx/error.h"
#include "rupx/hash.h"

#define TAG "RUPX/genesis:"
#define TAG_LEN 13

static void hex(const uint8_t *p, size_t n) {
    size_t i;
    for (i = 0; i < n; i++) printf("%02x", p[i]);
}

static long unhex(const char *s, uint8_t *out, size_t cap) {
    size_t n = strlen(s), i;
    unsigned v;
    if (n % 2 || n / 2 > cap) return -1;
    for (i = 0; i < n; i += 2) {
        if (sscanf(s + i, "%2x", &v) != 1) return -1;
        out[i / 2] = (uint8_t)v;
    }
    return (long)(n / 2);
}

static int verify(const char *block_hex, const char *headline) {
    static uint8_t blk[4096];
    static rupx_tx txs[2];
    static rupx_txin ins[4];
    static rupx_txout outs[8];
    rupx_block b;
    uint8_t want[TAG_LEN + 32], h[32];
    long len = unhex(block_hex, blk, sizeof blk);
    size_t k;
    int committed = 0, spendable = 0;
    memcpy(want, TAG, TAG_LEN);
    rupx_sha256((const uint8_t *)headline, strlen(headline), want + TAG_LEN);
    if (len < 0 || rupx_block_parse(&b, blk, (size_t)len, txs, 2, ins, 4, outs, 8) != RUPX_OK) {
        printf("{\"valid\":false,\"reason\":\"not a well-formed block\"}\n");
        return 1;
    }
    for (k = 0; k < b.txs[0].n_out; k++) {
        const rupx_txout *o = &b.txs[0].out[k];
        if (o->type != RUPX_NULL_DATA || o->amount) spendable++;
        if (o->type == RUPX_NULL_DATA && o->payload_len == sizeof want && memcmp(o->payload, want, sizeof want) == 0)
            committed = 1;
    }
    rupx_block_hash(&b.header, h);
    printf("{\"valid\":%s,\"hash\":\"", committed && !spendable && b.n_tx == 1 && b.txs[0].in[0].prev_index == 0 ? "true" : "false");
    hex(h, 32);
    printf("\",\"commits_to_headline\":%s,\"spendable_outputs\":%d,\"transactions\":%zu,\"timestamp\":%llu}\n",
           committed ? "true" : "false", spendable, b.n_tx, (unsigned long long)b.header.timestamp);
    return committed && !spendable && b.n_tx == 1 ? 0 : 1;
}

int main(int argc, char **argv) {
    const char *headline = NULL, *to_verify = NULL;
    unsigned long long t = 0;
    unsigned long pow_limit = 0x1f00ffffUL;
    uint8_t commitment[TAG_LEN + 32], blk[1024], h[32];
    size_t len;
    rupx_reader r;
    rupx_block_header hd;
    int i;
    for (i = 1; i + 1 < argc; i += 2) {
        if (strcmp(argv[i], "--headline") == 0) headline = argv[i + 1];
        else if (strcmp(argv[i], "--time") == 0) t = strtoull(argv[i + 1], NULL, 10);
        else if (strcmp(argv[i], "--pow-limit") == 0) pow_limit = strtoul(argv[i + 1], NULL, 0);
        else if (strcmp(argv[i], "--verify") == 0) to_verify = argv[i + 1];
    }
    if (!headline || (!to_verify && !t)) {
        fprintf(stderr, "usage: make_genesis --headline TEXT --time UNIX [--pow-limit 0x..] | --verify HEX --headline TEXT\n");
        return 2;
    }
    if (to_verify) return verify(to_verify, headline);
    memcpy(commitment, TAG, TAG_LEN);
    rupx_sha256((const uint8_t *)headline, strlen(headline), commitment + TAG_LEN);
    if (rupx_genesis_build_custom(commitment, sizeof commitment, t, (uint32_t)pow_limit, blk, sizeof blk, &len)) {
        fprintf(stderr, "make_genesis: build failed\n");
        return 1;
    }
    rupx_reader_init(&r, blk, len);
    rupx_header_read(&r, &hd);
    rupx_block_hash(&hd, h);
    printf("{\"hash\":\"");
    hex(h, 32);
    printf("\",\"headline_sha256\":\"");
    hex(commitment + TAG_LEN, 32);
    printf("\",\"timestamp\":%llu,\"pow_limit\":\"0x%08lx\",\"block\":\"", t, pow_limit);
    hex(blk, len);
    printf("\"}\n");
    return 0;
}
