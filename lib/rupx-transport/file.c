#define _POSIX_C_SOURCE 200809L
#include "rupx/file.h"

#include <dirent.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

#include "rupx/error.h"
#include "rupx/offline.h"
#include "rupx/os.h"

#define MAX_QUEUED 4096

typedef struct {
    rupx_net net;
    char dir[512];
    unsigned seq;
    uint8_t *queue[MAX_QUEUED]; /* envelopes from the bundle being delivered */
    size_t qlen[MAX_QUEUED], qhead, qtail;
} file_state;

static rupx_transport_caps file_caps(const rupx_transport *t) {
    rupx_transport_caps c;
    (void)t;
    c.name = "file";
    c.bandwidth = RUPX_BW_HIGH;
    c.direction = RUPX_DIR_DUPLEX;
    c.latency = RUPX_LAT_STORE_FORWARD;
    c.max_payload = RUPX_MAX_PAYLOAD;
    return c;
}

static int cfg_get(const char *cfg, const char *key, char *out, size_t cap) {
    const char *p = strstr(cfg, key), *e;
    size_t n;
    if (!p || p[strlen(key)] != '=') return 0;
    p += strlen(key) + 1;
    e = strchr(p, ';');
    n = e ? (size_t)(e - p) : strlen(p);
    if (n >= cap) return 0;
    memcpy(out, p, n);
    out[n] = '\0';
    return 1;
}

static int file_open(rupx_transport *t, const char *cfg) {
    file_state *s = calloc(1, sizeof *s);
    char net[16], path[600];
    if (!s) return -RUPX_ERR_IO;
    t->impl = s;
    if (!cfg_get(cfg, "dir", s->dir, sizeof s->dir) || !cfg_get(cfg, "net", net, sizeof net)) return -RUPX_ERR_BAD_CONFIG;
    s->net = strcmp(net, "mainnet") == 0 ? RUPX_NET_MAINNET : strcmp(net, "testnet") == 0 ? RUPX_NET_TESTNET : RUPX_NET_REGTEST;
    mkdir(s->dir, 0700);
    snprintf(path, sizeof path, "%s/in", s->dir);
    mkdir(path, 0700);
    snprintf(path, sizeof path, "%s/out", s->dir);
    mkdir(path, 0700);
    return 0;
}

static int file_send(rupx_transport *t, const char *peer, const uint8_t *env, size_t len) {
    file_state *s = t->impl;
    char path[700];
    const uint8_t *e[1];
    (void)peer;
    e[0] = env;
    snprintf(path, sizeof path, "%s/out/%06u.rupxb", s->dir, s->seq++);
    return rupx_bundle_write(path, s->net, e, &len, 1) == RUPX_OK ? 0 : -RUPX_ERR_IO;
}

static void enqueue(void *ctx, const uint8_t *env, size_t len) {
    file_state *s = ctx;
    if (s->qtail - s->qhead == MAX_QUEUED || !(s->queue[s->qtail % MAX_QUEUED] = malloc(len))) return;
    memcpy(s->queue[s->qtail % MAX_QUEUED], env, len);
    s->qlen[s->qtail++ % MAX_QUEUED] = len;
}

static int file_recv(rupx_transport *t, char *peer, size_t peer_cap, uint8_t *buf, size_t cap) {
    file_state *s = t->impl;
    if (s->qhead == s->qtail) { /* load the next bundle from the inbox */
        char dir[600], path[1200], done[1210];
        DIR *d;
        struct dirent *de;
        snprintf(dir, sizeof dir, "%s/in", s->dir);
        if (!(d = opendir(dir))) return 0;
        while (s->qhead == s->qtail && (de = readdir(d))) {
            size_t n = strlen(de->d_name);
            if (n < 7 || strcmp(de->d_name + n - 6, ".rupxb") != 0) continue;
            snprintf(path, sizeof path, "%s/%s", dir, de->d_name);
            rupx_bundle_read(path, s->net, enqueue, s); /* whole envelopes before any damage still arrive */
            snprintf(done, sizeof done, "%s.done", path);
            rename(path, done);
        }
        closedir(d);
        if (s->qhead == s->qtail) return 0;
    }
    {
        size_t i = s->qhead++ % MAX_QUEUED, n = s->qlen[i];
        int r = n <= cap ? (int)n : -RUPX_ERR_BUFFER_FULL;
        if (n <= cap) memcpy(buf, s->queue[i], n);
        free(s->queue[i]);
        snprintf(peer, peer_cap, "file");
        return r;
    }
}

static void file_close(rupx_transport *t) {
    file_state *s = t->impl;
    if (!s) return;
    while (s->qhead != s->qtail) free(s->queue[s->qhead++ % MAX_QUEUED]);
    free(s);
    t->impl = NULL;
}

const rupx_transport_ops rupx_file_ops = {file_caps, file_open, file_send, file_recv, file_close};
