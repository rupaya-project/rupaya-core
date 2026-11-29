#include "vectors.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int hexval(char c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

long rupx_hex_decode(const char *hex, size_t hex_len, uint8_t *out, size_t cap) {
    size_t i;
    if (hex_len % 2 != 0 || hex_len / 2 > cap) return -1;
    for (i = 0; i < hex_len; i += 2) {
        int hi = hexval(hex[i]), lo = hexval(hex[i + 1]);
        if (hi < 0 || lo < 0) return -1;
        out[i / 2] = (uint8_t)((hi << 4) | lo);
    }
    return (long)(hex_len / 2);
}

/* Reads one line of any length; returns NULL at EOF with nothing read. Caller frees. */
static char *read_line(FILE *f) {
    size_t cap = 256, len = 0;
    int c;
    char *buf = malloc(cap);
    if (!buf) return NULL;
    while ((c = fgetc(f)) != EOF && c != '\n') {
        if (len + 1 >= cap) {
            char *nb = realloc(buf, cap * 2);
            if (!nb) { free(buf); return NULL; }
            buf = nb;
            cap *= 2;
        }
        buf[len++] = (char)c;
    }
    if (c == EOF && len == 0) { free(buf); return NULL; }
    if (len > 0 && buf[len - 1] == '\r') len--;
    buf[len] = '\0';
    return buf;
}

static char *trim(char *s) {
    char *e;
    while (*s == ' ' || *s == '\t') s++;
    e = s + strlen(s);
    while (e > s && (e[-1] == ' ' || e[-1] == '\t')) e--;
    *e = '\0';
    return s;
}

int rupx_vectors_load(const char *path, rupx_vector_cb cb, void *ctx) {
    FILE *f = fopen(path, "r");
    char *line;
    int lineno = 0, count = 0, result = 0;
    if (!f) return -1;

    while ((line = read_line(f)) != NULL) {
        char *name, *input, *expected, *p1, *p2;
        uint8_t *in_buf = NULL, *ex_buf = NULL;
        long in_len, ex_len = 0;
        rupx_vector v;
        lineno++;

        name = trim(line);
        if (*name == '\0' || *name == '#') { free(line); continue; }

        p1 = strchr(name, '|');
        p2 = p1 ? strchr(p1 + 1, '|') : NULL;
        if (!p1 || !p2 || strchr(p2 + 1, '|')) { result = -lineno; free(line); break; }
        *p1 = '\0';
        *p2 = '\0';
        name = trim(name);
        input = trim(p1 + 1);
        expected = trim(p2 + 1);

        in_buf = malloc(strlen(input) / 2 + 1);
        ex_buf = malloc(strlen(expected) / 2 + 1);
        in_len = in_buf ? rupx_hex_decode(input, strlen(input), in_buf, strlen(input) / 2) : -1;

        memset(&v, 0, sizeof v);
        if (strncmp(expected, "ERR:", 4) == 0 && expected[4] != '\0') {
            v.error = expected + 4;
        } else if (ex_buf) {
            ex_len = rupx_hex_decode(expected, strlen(expected), ex_buf, strlen(expected) / 2);
        } else {
            ex_len = -1;
        }

        if (*name == '\0' || in_len < 0 || ex_len < 0) {
            result = -lineno;
            free(in_buf); free(ex_buf); free(line);
            break;
        }

        v.name = name;
        v.input = in_buf;
        v.input_len = (size_t)in_len;
        v.expected = v.error ? NULL : ex_buf;
        v.expected_len = (size_t)ex_len;
        v.line = lineno;
        count++;
        {
            int stop = cb(&v, ctx);
            free(in_buf); free(ex_buf); free(line);
            if (stop) break;
        }
    }
    fclose(f);
    return result < 0 ? result : count;
}
