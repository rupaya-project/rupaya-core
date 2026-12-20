#define _POSIX_C_SOURCE 200809L
#include "rupx/qr.h"

#include <dirent.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

#include "qrencode.h"
#include "rupx/error.h"
#include "rupx/offline.h"
#include "rupx/os.h"

typedef struct {
    rupx_net net;
    char dir[512];
    unsigned seq;
} qr_state;

static QRcode *encode(const char *text) {
    /* Our text is "RUPX:" + base45, entirely in the QR alphanumeric set. libqrencode accepts only
     * 8-bit or Kanji as a hint and picks alphanumeric mode itself for such text. */
    return QRcode_encodeString(text, 0, QR_ECLEVEL_M, QR_MODE_8, 1);
}

int rupx_qr_svg(const char *text, const char *path, int *version) {
    QRcode *q = encode(text);
    FILE *f;
    int x, y, w;
    if (!q) return RUPX_ERR_TOO_LONG;
    w = q->width;
    *version = q->version;
    if (!(f = fopen(path, "w"))) {
        QRcode_free(q);
        return RUPX_ERR_IO;
    }
    fprintf(f, "<svg xmlns=\"http://www.w3.org/2000/svg\" viewBox=\"0 0 %d %d\" shape-rendering=\"crispEdges\">"
               "<rect width=\"%d\" height=\"%d\" fill=\"#fff\"/><path fill=\"#000\" d=\"", w + 8, w + 8, w + 8, w + 8);
    for (y = 0; y < w; y++)
        for (x = 0; x < w; x++)
            if (q->data[y * w + x] & 1) fprintf(f, "M%d %dh1v1h-1z", x + 4, y + 4);
    fprintf(f, "\"/></svg>\n");
    QRcode_free(q);
    return fclose(f) == 0 ? RUPX_OK : RUPX_ERR_IO;
}

int rupx_qr_print(const char *text, FILE *out, int *version) {
    QRcode *q = encode(text);
    int x, y, w;
    if (!q) return RUPX_ERR_TOO_LONG;
    w = q->width;
    *version = q->version;
    for (y = -2; y < w + 2; y += 2) { /* quiet zone of 2 modules, light on dark terminals */
        for (x = -2; x < w + 2; x++) {
            int top = y >= 0 && y < w && x >= 0 && x < w && (q->data[y * w + x] & 1);
            int bot = y + 1 >= 0 && y + 1 < w && x >= 0 && x < w && (q->data[(y + 1) * w + x] & 1);
            fputs(top ? (bot ? " " : "\xe2\x96\x84") : (bot ? "\xe2\x96\x80" : "\xe2\x96\x88"), out);
        }
        fputc('\n', out);
    }
    QRcode_free(q);
    return RUPX_OK;
}

static rupx_transport_caps qr_caps(const rupx_transport *t) {
    rupx_transport_caps c;
    (void)t;
    c.name = "qr";
    c.bandwidth = RUPX_BW_TINY;
    c.direction = RUPX_DIR_DUPLEX;
    c.latency = RUPX_LAT_STORE_FORWARD;
    c.max_payload = RUPX_QR_MAX_ENVELOPE;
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

static int qr_open(rupx_transport *t, const char *cfg) {
    qr_state *s = calloc(1, sizeof *s);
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

static int qr_send(rupx_transport *t, const char *peer, const uint8_t *env, size_t len) {
    qr_state *s = t->impl;
    char text[400], path[700];
    FILE *f;
    int version;
    (void)peer;
    if (len > RUPX_QR_MAX_ENVELOPE || rupx_text_encode(env, len, text, sizeof text)) return -RUPX_ERR_TOO_LONG;
    snprintf(path, sizeof path, "%s/out/%06u.txt", s->dir, s->seq);
    if (!(f = fopen(path, "w"))) return -RUPX_ERR_IO;
    fprintf(f, "%s\n", text);
    fclose(f);
    snprintf(path, sizeof path, "%s/out/%06u.svg", s->dir, s->seq++);
    return rupx_qr_svg(text, path, &version) == RUPX_OK ? 0 : -RUPX_ERR_IO;
}

static int qr_recv(rupx_transport *t, char *peer, size_t peer_cap, uint8_t *buf, size_t cap) {
    qr_state *s = t->impl;
    char dir[600], path[1200], done[1210], text[2048];
    DIR *d;
    struct dirent *de;
    int got = 0;
    snprintf(dir, sizeof dir, "%s/in", s->dir);
    if (!(d = opendir(dir))) return 0;
    while (!got && (de = readdir(d))) {
        size_t n = strlen(de->d_name);
        FILE *f;
        long len;
        if (n < 5 || strcmp(de->d_name + n - 4, ".txt") != 0) continue;
        snprintf(path, sizeof path, "%s/%s", dir, de->d_name);
        if (!(f = fopen(path, "r"))) continue;
        len = fgets(text, sizeof text, f) ? rupx_text_decode(text, buf, cap) : -1;
        fclose(f);
        snprintf(done, sizeof done, "%s.done", path);
        rename(path, done); /* never read twice; bad scans are kept for inspection */
        if (len > 0) {
            snprintf(peer, peer_cap, "qr");
            got = (int)len;
        }
    }
    closedir(d);
    return got;
}

static void qr_close(rupx_transport *t) {
    free(t->impl);
    t->impl = NULL;
}

const rupx_transport_ops rupx_qr_ops = {qr_caps, qr_open, qr_send, qr_recv, qr_close};
