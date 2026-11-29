#include "json.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

char *rupx_json_str(const char *json, const char *key, const char **from) {
    char pat[64];
    const char *p, *e;
    char *out;
    snprintf(pat, sizeof pat, "\"%s\":\"", key);
    if (!(p = strstr(from && *from ? *from : json, pat))) return NULL;
    p += strlen(pat);
    if (!(e = strchr(p, '"')) || !(out = malloc((size_t)(e - p) + 1))) return NULL;
    memcpy(out, p, (size_t)(e - p));
    out[e - p] = '\0';
    if (from) *from = e + 1;
    return out;
}

int rupx_json_uint(const char *json, const char *key, uint64_t *out) {
    char pat[64];
    const char *p;
    snprintf(pat, sizeof pat, "\"%s\":", key);
    if (!(p = strstr(json, pat))) return 0;
    p += strlen(pat);
    if (*p < '0' || *p > '9') return 0;
    *out = strtoull(p, NULL, 10);
    return 1;
}

long rupx_unhex(const char *s, uint8_t *out, size_t cap) {
    size_t n = strlen(s), i;
    if (n % 2 || n / 2 > cap) return -1;
    for (i = 0; i < n; i += 2) {
        int v[2], j;
        for (j = 0; j < 2; j++) {
            char c = s[i + (size_t)j];
            v[j] = c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : c >= 'A' && c <= 'F' ? c - 'A' + 10 : -1;
            if (v[j] < 0) return -1;
        }
        out[i / 2] = (uint8_t)(v[0] << 4 | v[1]);
    }
    return (long)(n / 2);
}

void rupx_tohex(const uint8_t *p, size_t n, char *out) {
    static const char hx[] = "0123456789abcdef";
    size_t i;
    for (i = 0; i < n; i++) {
        out[2 * i] = hx[p[i] >> 4];
        out[2 * i + 1] = hx[p[i] & 15];
    }
    out[2 * n] = '\0';
}
