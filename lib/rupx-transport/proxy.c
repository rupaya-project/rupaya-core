#define _POSIX_C_SOURCE 200809L
#include "rupx/proxy.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#ifndef _WIN32
#include <poll.h>
#include <unistd.h>
#endif

#include "rupx/os.h"

#include "rupx/error.h"
#include "rupx/hash.h"

static int wait_in(int fd, int ms) {
    struct pollfd p;
    p.fd = fd;
    p.events = POLLIN;
    return poll(&p, 1, ms) == 1 ? 0 : -1;
}

static int read_n(int fd, uint8_t *buf, size_t n, int ms) {
    size_t got = 0;
    while (got < n) {
        ssize_t r;
        if (wait_in(fd, ms) || (r = rupx_sock_read(fd, buf + got, n - got)) <= 0) return -1;
        got += (size_t)r;
    }
    return 0;
}

static int write_all(int fd, const void *buf, size_t n) {
    const uint8_t *p = buf;
    while (n) {
        ssize_t w = rupx_sock_write(fd, p, n);
        if (w <= 0) return -1;
        p += w;
        n -= (size_t)w;
    }
    return 0;
}

int rupx_socks5_connect(int fd, const char *host, uint16_t port, const char *user, const char *pass, int timeout_ms) {
    uint8_t req[600], rep[262];
    size_t hl = strlen(host), n = 0;
    int auth = user && pass;
    if (hl == 0 || hl > 255) return RUPX_ERR_BAD_CONFIG;
    /* Greeting: offer "no auth", or "username/password" when credentials are given. */
    req[n++] = 0x05;
    req[n++] = 1;
    req[n++] = auth ? 0x02 : 0x00;
    if (write_all(fd, req, n) || read_n(fd, rep, 2, timeout_ms) || rep[0] != 0x05 || rep[1] != req[2]) return RUPX_ERR_IO;
    if (auth) { /* RFC 1929: also how pluggable transports receive per-bridge arguments */
        size_t ul = strlen(user), pl = strlen(pass);
        if (ul == 0 || ul > 255 || pl > 255) return RUPX_ERR_BAD_CONFIG;
        n = 0;
        req[n++] = 0x01;
        req[n++] = (uint8_t)ul;
        memcpy(req + n, user, ul);
        n += ul;
        if (pl == 0) { /* RFC 1929 needs PLEN >= 1; PT 1.0 sends a single NUL byte */
            req[n++] = 1;
            req[n++] = 0;
        } else {
            req[n++] = (uint8_t)pl;
            memcpy(req + n, pass, pl);
            n += pl;
        }
        if (write_all(fd, req, n) || read_n(fd, rep, 2, timeout_ms) || rep[1] != 0x00) return RUPX_ERR_IO;
    }
    n = 0;
    req[n++] = 0x05; /* CONNECT, ATYP 3 = domain name (resolved by the proxy, never by us) */
    req[n++] = 0x01;
    req[n++] = 0x00;
    req[n++] = 0x03;
    req[n++] = (uint8_t)hl;
    memcpy(req + n, host, hl);
    n += hl;
    req[n++] = (uint8_t)(port >> 8);
    req[n++] = (uint8_t)port;
    if (write_all(fd, req, n) || read_n(fd, rep, 4, timeout_ms) || rep[0] != 0x05 || rep[1] != 0x00) return RUPX_ERR_IO;
    switch (rep[3]) { /* bound address: read and discard */
    case 0x01: return read_n(fd, rep, 4 + 2, timeout_ms) ? RUPX_ERR_IO : RUPX_OK;
    case 0x04: return read_n(fd, rep, 16 + 2, timeout_ms) ? RUPX_ERR_IO : RUPX_OK;
    case 0x03:
        if (read_n(fd, rep, 1, timeout_ms)) return RUPX_ERR_IO;
        return read_n(fd, rep + 1, (size_t)rep[0] + 2, timeout_ms) ? RUPX_ERR_IO : RUPX_OK;
    default: return RUPX_ERR_IO;
    }
}

long rupx_read_line(int fd, char *buf, size_t cap, int timeout_ms) {
    size_t n = 0;
    while (n + 1 < cap) {
        char c;
        if (wait_in(fd, timeout_ms) || rupx_sock_read(fd, &c, 1) != 1) return -1;
        if (c == '\n') {
            buf[n] = '\0';
            return (long)n;
        }
        buf[n++] = c;
    }
    return -1;
}

/* Send a SAM command and require "<expect> ... RESULT=OK" in the reply; copy KEY=value if asked. */
static int sam_cmd(int fd, const char *cmd, const char *expect, const char *key, char *val, size_t cap, int ms) {
    char line[2048], pat[64];
    const char *p;
    if (write_all(fd, cmd, strlen(cmd)) || rupx_read_line(fd, line, sizeof line, ms) < 0) return RUPX_ERR_IO;
    if (strncmp(line, expect, strlen(expect)) != 0 || !strstr(line, "RESULT=OK")) return RUPX_ERR_IO;
    if (!key) return RUPX_OK;
    snprintf(pat, sizeof pat, " %s=", key);
    if (!(p = strstr(line, pat))) return RUPX_ERR_IO;
    p += strlen(pat);
    if (strcspn(p, " ") >= cap) return RUPX_ERR_BUFFER_FULL;
    memcpy(val, p, strcspn(p, " "));
    val[strcspn(p, " ")] = '\0';
    return RUPX_OK;
}

int rupx_sam_hello(int fd, int ms) {
    return sam_cmd(fd, "HELLO VERSION MIN=3.1 MAX=3.1\n", "HELLO REPLY", NULL, NULL, 0, ms);
}

int rupx_sam_session_create(int fd, const char *id, char *dest, size_t cap, int ms) {
    char cmd[256];
    snprintf(cmd, sizeof cmd, "SESSION CREATE STYLE=STREAM ID=%s DESTINATION=TRANSIENT SIGNATURE_TYPE=7\n", id);
    return sam_cmd(fd, cmd, "SESSION STATUS", "DESTINATION", dest, cap, ms);
}

int rupx_sam_lookup(int fd, const char *name, char *dest, size_t cap, int ms) {
    char cmd[256];
    snprintf(cmd, sizeof cmd, "NAMING LOOKUP NAME=%s\n", name);
    return sam_cmd(fd, cmd, "NAMING REPLY", "VALUE", dest, cap, ms);
}

int rupx_sam_stream_connect(int fd, const char *id, const char *dest, int ms) {
    size_t cap = strlen(dest) + 128;
    char *cmd = malloc(cap);
    int err;
    if (!cmd) return RUPX_ERR_IO;
    snprintf(cmd, cap, "STREAM CONNECT ID=%s DESTINATION=%s SILENT=false\n", id, dest);
    err = sam_cmd(fd, cmd, "STREAM STATUS", NULL, NULL, 0, ms);
    free(cmd);
    return err;
}

int rupx_sam_stream_accept(int fd, const char *id, int ms) {
    char cmd[128];
    snprintf(cmd, sizeof cmd, "STREAM ACCEPT ID=%s SILENT=false\n", id);
    return sam_cmd(fd, cmd, "STREAM STATUS", NULL, NULL, 0, ms);
}

int rupx_sam_b32(const char *line, char *out, size_t cap) {
    static const char b32[] = "abcdefghijklmnopqrstuvwxyz234567";
    size_t n = strcspn(line, " "), i, bytes = 0, o = 0;
    uint8_t *bin = malloc(n), h[32];
    uint32_t acc = 0;
    int bits = 0;
    if (!bin || cap < 52 + 9) { free(bin); return RUPX_ERR_BUFFER_FULL; }
    for (i = 0; i < n; i++) { /* I2P base64: standard alphabet with '-' and '~' for '+' and '/' */
        char c = line[i];
        int v = c >= 'A' && c <= 'Z' ? c - 'A' : c >= 'a' && c <= 'z' ? c - 'a' + 26 : c >= '0' && c <= '9' ? c - '0' + 52
              : c == '-' ? 62 : c == '~' ? 63 : c == '=' ? -2 : -1;
        if (v == -2) break;
        if (v < 0) { free(bin); return RUPX_ERR_BAD_CONFIG; }
        acc = acc << 6 | (uint32_t)v;
        bits += 6;
        if (bits >= 8) {
            bits -= 8;
            bin[bytes++] = (uint8_t)(acc >> bits);
        }
    }
    rupx_sha256(bin, bytes, h);
    free(bin);
    acc = 0;
    bits = 0;
    for (i = 0; i < 32; i++) {
        acc = acc << 8 | h[i];
        bits += 8;
        while (bits >= 5) {
            bits -= 5;
            out[o++] = b32[(acc >> bits) & 31];
        }
    }
    if (bits) out[o++] = b32[(acc << (5 - bits)) & 31];
    memcpy(out + o, ".b32.i2p", 9);
    return RUPX_OK;
}
