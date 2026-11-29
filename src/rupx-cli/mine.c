/* Single-thread miner over RPC (T058). Multi-threaded fast-mode mining comes with T076. */
#include "mine.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "miner.h"

/* Return a malloc'd copy of the string value of "key" in a flat JSON reply. */
static char *json_str(const char *json, const char *key) {
    char pat[64];
    const char *p, *e;
    char *out;
    snprintf(pat, sizeof pat, "\"%s\":\"", key);
    if (!(p = strstr(json, pat))) return NULL;
    p += strlen(pat);
    if (!(e = strchr(p, '"')) || !(out = malloc((size_t)(e - p) + 1))) return NULL;
    memcpy(out, p, (size_t)(e - p));
    out[e - p] = '\0';
    return out;
}

static long from_hex(const char *s, uint8_t *out, size_t cap) {
    size_t n = strlen(s), i;
    if (n % 2 || n / 2 > cap) return -1;
    for (i = 0; i < n; i += 2) {
        unsigned v;
        if (sscanf(s + i, "%2x", &v) != 1) return -1;
        out[i / 2] = (uint8_t)v;
    }
    return (long)(n / 2);
}

static void to_hex(const uint8_t *p, size_t n, char *out) {
    static const char hx[] = "0123456789abcdef";
    size_t i;
    for (i = 0; i < n; i++) {
        out[2 * i] = hx[p[i] >> 4];
        out[2 * i + 1] = hx[p[i] & 15];
    }
    out[2 * n] = '\0';
}

int rupx_cli_generate(int n, const char *payout_hex) {
    static uint8_t block[RUPX_MAX_BLOCK_SIZE];
    static char hex[2 * RUPX_MAX_BLOCK_SIZE + 1];
    int i;
    for (i = 0; i < n; i++) {
        const char *tmpl_args[2], *submit_args[2];
        char *reply, *bhex, *shex, *sub;
        uint8_t seed[32];
        long len;
        tmpl_args[0] = "getblocktemplate";
        tmpl_args[1] = payout_hex;
        if (!(reply = rupx_cli_call(2, tmpl_args))) {
            fprintf(stderr, "rupx-cli: cannot reach rupxd\n");
            return 1;
        }
        bhex = json_str(reply, "block");
        shex = json_str(reply, "seed");
        if (!bhex || !shex || (len = from_hex(bhex, block, sizeof block)) < 0 || from_hex(shex, seed, 32) != 32) {
            fprintf(stderr, "rupx-cli: bad template: %s", reply);
            free(reply); free(bhex); free(shex);
            return 1;
        }
        free(reply); free(bhex); free(shex);
        if (rupx_template_grind(seed, block, UINT64_MAX) != RUPX_OK) {
            fprintf(stderr, "rupx-cli: mining failed\n");
            return 1;
        }
        to_hex(block, (size_t)len, hex);
        submit_args[0] = "submitblock";
        submit_args[1] = hex;
        if (!(sub = rupx_cli_call(2, submit_args))) return 1;
        fputs(sub, stdout);
        if (strstr(sub, "\"error\"")) {
            free(sub);
            return 1;
        }
        free(sub);
    }
    return 0;
}
