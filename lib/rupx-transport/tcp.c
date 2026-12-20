/* TCP transport plugin: non-blocking POSIX sockets, envelope framing per SPEC.md §6.1.
 * It frames envelopes (to find message boundaries) but never interprets payloads. */
#if defined(__APPLE__)
#define _DARWIN_C_SOURCE /* SO_NOSIGPIPE */
#else
#define _POSIX_C_SOURCE 200809L
#endif

#include "rupx/tcp.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#ifndef _WIN32
#include <arpa/inet.h>
#include <errno.h>
#include <fcntl.h>
#include <netinet/in.h>
#include <poll.h>
#include <sys/socket.h>
#include <unistd.h>
#endif

#include "rupx/os.h"

#include "rupx/envelope.h"
#include "rupx/error.h"
#include "rupx/proxy.h"
#include "rupx/pt.h"

#ifdef RUPX_HAVE_BLUETOOTH
#include <bluetooth/bluetooth.h>
#include <bluetooth/rfcomm.h>
#endif

#define MAX_CONNS 125          /* shortcut: fixed cap; make configurable with the peer manager (T054) */
#define IO_TIMEOUT_MS 5000
#define PROXY_TIMEOUT_MS 60000 /* Tor circuits and I2P tunnels can take tens of seconds */
#define READ_CHUNK 65536
#define MAX_FRAME (RUPX_MAX_PAYLOAD + RUPX_ENVELOPE_OVERHEAD)

#ifdef MSG_NOSIGNAL
#define SEND_FLAGS MSG_NOSIGNAL
#else
#define SEND_FLAGS 0
#endif

typedef struct {
    int fd;
    char peer[RUPX_ADDR_MAX];
    uint8_t *buf;
    size_t len, cap;
} conn;

enum { MODE_PLAIN, MODE_SOCKS5, MODE_SAM, MODE_BT };

typedef struct {
    rupx_net net;
    int mode;
    char name[16];
    struct sockaddr_in proxy;   /* SOCKS5 proxy or SAM bridge */
    char sam_id[32];
    int sam_ctl;                /* SAM session control socket (must stay open) */
    int sam_accept;             /* socket waiting in STREAM ACCEPT, or -1 */
    rupx_pt pt;                 /* managed pluggable-transport client, if any */
    int listen_fd;
    uint16_t port;
    conn conns[MAX_CONNS];
    size_t n_conns;
    size_t rr; /* round-robin start for fairness between peers */
} tcp_state;

static rupx_transport_caps tcp_caps(const rupx_transport *t) {
    rupx_transport_caps c;
    const tcp_state *s = t->impl;
    c.name = s ? s->name : "tcp";
    c.bandwidth = RUPX_BW_HIGH;
    c.direction = RUPX_DIR_DUPLEX;
    c.latency = RUPX_LAT_LIVE;
    c.max_payload = RUPX_MAX_PAYLOAD;
    return c;
}

static int set_nonblocking(int fd) { return rupx_sock_nonblock(fd, 1); }

static void no_sigpipe(int fd) {
#ifdef SO_NOSIGPIPE
    int one = 1;
    setsockopt(fd, SOL_SOCKET, SO_NOSIGPIPE, &one, sizeof one); /* macOS only: never on Windows */
#else
    (void)fd;
#endif
}

/* Plain mode takes IPv4 literals ("a.b.c.d:port"); names go to a proxy (Tor/I2P), never to DNS (FR-025).
 * shortcut: no IPv6 yet; add it when a deployment needs it. */
static int parse_addr(const char *s, struct sockaddr_in *out) {
    char host[32];
    const char *colon = strrchr(s, ':');
    long port;
    char *end;
    if (!colon || (size_t)(colon - s) >= sizeof host) return -1;
    memcpy(host, s, (size_t)(colon - s));
    host[colon - s] = '\0';
    port = strtol(colon + 1, &end, 10);
    if (*end || port < 0 || port > 65535) return -1;
    memset(out, 0, sizeof *out);
    out->sin_family = AF_INET;
    out->sin_port = htons((uint16_t)port);
    return inet_pton(AF_INET, host, &out->sin_addr) == 1 ? 0 : -1;
}

static void format_addr(const struct sockaddr_in *a, char *out, size_t cap) {
    char host[INET_ADDRSTRLEN];
    inet_ntop(AF_INET, &a->sin_addr, host, sizeof host);
    snprintf(out, cap, "%s:%u", host, ntohs(a->sin_port));
}

static int config_value(const char *config, const char *key, char *out, size_t cap) {
    size_t klen = strlen(key);
    const char *p = config;
    while (p && *p) {
        const char *end = strchr(p, ';');
        size_t len = end ? (size_t)(end - p) : strlen(p);
        if (len > klen && strncmp(p, key, klen) == 0 && p[klen] == '=') {
            if (len - klen - 1 >= cap) return -1;
            memcpy(out, p + klen + 1, len - klen - 1);
            out[len - klen - 1] = '\0';
            return 1;
        }
        p = end ? end + 1 : NULL;
    }
    return 0;
}

static void drop_conn(tcp_state *s, size_t i) {
    rupx_sock_close(s->conns[i].fd);
    free(s->conns[i].buf);
    s->conns[i] = s->conns[--s->n_conns];
}

static conn *add_conn(tcp_state *s, int fd, const char *peer) {
    conn *c;
    if (s->n_conns == MAX_CONNS) return NULL;
    c = &s->conns[s->n_conns++];
    memset(c, 0, sizeof *c);
    c->fd = fd;
    snprintf(c->peer, sizeof c->peer, "%s", peer);
    no_sigpipe(fd);
    return c;
}

static int tcp_open(rupx_transport *t, const char *config) {
    tcp_state *s = calloc(1, sizeof *s);
    char net[16], listen_addr[32];
    char v[256];
    if (!s) return -RUPX_ERR_IO;
    rupx_os_net_init();
    t->impl = s;
    s->listen_fd = s->sam_ctl = s->sam_accept = -1;
    s->pt.pid = -1;
    s->pt.stdin_fd = s->pt.stdout_fd = -1;
    snprintf(s->name, sizeof s->name, "tcp");
    if (config_value(config, "net", net, sizeof net) != 1) return -RUPX_ERR_BAD_CONFIG;
    if (config_value(config, "pt", v, sizeof v) == 1) {
        char method[32], state[256], socks[64];
        if (config_value(config, "ptmethod", method, sizeof method) != 1) return -RUPX_ERR_BAD_CONFIG;
        if (config_value(config, "ptstate", state, sizeof state) != 1) snprintf(state, sizeof state, ".");
        if (rupx_pt_launch(&s->pt, v, method, state, socks, sizeof socks, PROXY_TIMEOUT_MS) ||
            parse_addr(socks, &s->proxy))
            return -RUPX_ERR_IO;
        s->mode = MODE_SOCKS5;
        snprintf(s->name, sizeof s->name, "pt-%.12s", method); /* name[16]: a label only, cut on purpose */
    } else if (config_value(config, "proxy", v, sizeof v) == 1) {
        if (parse_addr(v, &s->proxy)) return -RUPX_ERR_BAD_CONFIG;
        s->mode = MODE_SOCKS5;
        snprintf(s->name, sizeof s->name, "tor");
    } else if (config_value(config, "sam", v, sizeof v) == 1) {
        char dest[1024];
        if (parse_addr(v, &s->proxy)) return -RUPX_ERR_BAD_CONFIG;
        s->mode = MODE_SAM;
        snprintf(s->name, sizeof s->name, "i2p");
        if (config_value(config, "samid", s->sam_id, sizeof s->sam_id) != 1) snprintf(s->sam_id, sizeof s->sam_id, "rupx%d", (int)getpid());
        if ((s->sam_ctl = socket(AF_INET, SOCK_STREAM, 0)) < 0 ||
            connect(s->sam_ctl, (struct sockaddr *)&s->proxy, sizeof s->proxy) != 0 ||
            rupx_sam_hello(s->sam_ctl, PROXY_TIMEOUT_MS) ||
            rupx_sam_session_create(s->sam_ctl, s->sam_id, dest, sizeof dest, PROXY_TIMEOUT_MS))
            return -RUPX_ERR_IO;
    } else if (config_value(config, "bt", v, sizeof v) == 1) {
#ifdef RUPX_HAVE_BLUETOOTH
        s->mode = MODE_BT;
        snprintf(s->name, sizeof s->name, "bt");
#else
        return -RUPX_ERR_BAD_CONFIG; /* built without BlueZ */
#endif
    }
    if (config_value(config, "name", v, sizeof v) == 1) snprintf(s->name, sizeof s->name, "%.15s", v);
    if (strcmp(net, "mainnet") == 0) s->net = RUPX_NET_MAINNET;
    else if (strcmp(net, "testnet") == 0) s->net = RUPX_NET_TESTNET;
    else if (strcmp(net, "regtest") == 0) s->net = RUPX_NET_REGTEST;
    else return -RUPX_ERR_BAD_CONFIG;

    if (config_value(config, "listen", listen_addr, sizeof listen_addr) == 1) {
        struct sockaddr_in a;
        socklen_t alen = sizeof a;
        int one = 1;
        if (parse_addr(listen_addr, &a) != 0) return -RUPX_ERR_BAD_CONFIG;
        if ((s->listen_fd = socket(AF_INET, SOCK_STREAM, 0)) < 0) return -RUPX_ERR_IO;
        setsockopt(s->listen_fd, SOL_SOCKET, SO_REUSEADDR, (const void *)&one, sizeof one);
        if (bind(s->listen_fd, (struct sockaddr *)&a, sizeof a) != 0 || listen(s->listen_fd, 16) != 0 ||
            set_nonblocking(s->listen_fd) != 0 ||
            getsockname(s->listen_fd, (struct sockaddr *)&a, &alen) != 0)
            return -RUPX_ERR_IO;
        s->port = ntohs(a.sin_port);
    }
    return 0;
}

static int wait_fd(int fd, short events) {
    struct pollfd p;
    p.fd = fd;
    p.events = events;
    return poll(&p, 1, IO_TIMEOUT_MS) == 1 ? 0 : -1;
}

static int connect_ipv4(const struct sockaddr_in *a, int timeout_ms) {
    int fd, soerr = 0;
    socklen_t sl = sizeof soerr;
    struct pollfd p;
    if ((fd = socket(AF_INET, SOCK_STREAM, 0)) < 0) return -1;
    set_nonblocking(fd);
    if (connect(fd, (const struct sockaddr *)a, sizeof *a) != 0) {
        p.fd = fd;
        p.events = POLLOUT;
        if (!rupx_sock_inprogress() || poll(&p, 1, timeout_ms) != 1 ||
            getsockopt(fd, SOL_SOCKET, SO_ERROR, (void *)&soerr, &sl) != 0 || soerr != 0) {
            rupx_sock_close(fd);
            return -1;
        }
    }
    return fd;
}

/* Blocking I/O for a proxy handshake, then back to non-blocking for framing. */
static void set_blocking(int fd, int on) { rupx_sock_nonblock(fd, !on); }

/* Split "host[:port][#args]" (args: pluggable-transport bridge arguments, "key=val;..."). */
static int split_peer(const char *peer, char *host, size_t hcap, uint16_t *port, char *args, size_t acap) {
    const char *hash = strchr(peer, '#'), *end = hash ? hash : peer + strlen(peer), *colon = end;
    long pv = 0;
    char *e;
    while (colon > peer && *colon != ':') colon--;
    if (colon == peer) colon = end; /* no port: I2P names need none */
    if (colon == peer || (size_t)(colon - peer) >= hcap) return -1;
    memcpy(host, peer, (size_t)(colon - peer));
    host[colon - peer] = '\0';
    if (colon != end) {
        pv = strtol(colon + 1, &e, 10);
        if (e != end || pv <= 0 || pv > 65535) return -1;
    }
    *port = (uint16_t)pv;
    args[0] = '\0';
    if (hash && strlen(hash + 1) < acap) snprintf(args, acap, "%s", hash + 1);
    return 0;
}

/* Open a stream to peer per the transport's mode; returns a non-blocking fd or -1. */
static int open_stream(tcp_state *s, const char *peer) {
    char host[RUPX_ADDR_MAX], args[512];
    uint16_t port;
    int fd = -1;
    if (s->mode == MODE_PLAIN) {
        struct sockaddr_in a;
        return parse_addr(peer, &a) == 0 ? connect_ipv4(&a, IO_TIMEOUT_MS) : -1;
    }
#ifdef RUPX_HAVE_BLUETOOTH
    if (s->mode == MODE_BT) { /* "XX:XX:XX:XX:XX:XX/channel" */
        struct sockaddr_rc a;
        char mac[18];
        int ch;
        if (sscanf(peer, "%17[0-9A-Fa-f:]/%d", mac, &ch) != 2 || ch < 1 || ch > 30) return -1;
        memset(&a, 0, sizeof a);
        a.rc_family = AF_BLUETOOTH;
        a.rc_channel = (uint8_t)ch;
        str2ba(mac, &a.rc_bdaddr);
        if ((fd = socket(AF_BLUETOOTH, SOCK_STREAM, BTPROTO_RFCOMM)) < 0) return -1;
        if (connect(fd, (struct sockaddr *)&a, sizeof a) != 0) { rupx_sock_close(fd); return -1; }
        set_nonblocking(fd);
        return fd;
    }
#endif
    if (split_peer(peer, host, sizeof host, &port, args, sizeof args)) return -1;
    if ((fd = connect_ipv4(&s->proxy, IO_TIMEOUT_MS)) < 0) return -1;
    set_blocking(fd, 1);
    if (s->mode == MODE_SOCKS5) {
        if (port == 0) { rupx_sock_close(fd); return -1; }
        /* PT 1.0: bridge arguments ("cert=...;iat-mode=0") travel as the SOCKS5 username, overflowing
         * into the password past 255 bytes. */
        char user_buf[256];
        const char *user = NULL, *pass = NULL;
        if (args[0]) {
            snprintf(user_buf, sizeof user_buf, "%.255s", args); /* the rest goes in the password */
            user = user_buf;
            pass = strlen(args) > 255 ? args + 255 : "";
        }
        if (rupx_socks5_connect(fd, host, port, user, pass, PROXY_TIMEOUT_MS)) { rupx_sock_close(fd); return -1; }
    } else { /* SAM: name lookup, then STREAM CONNECT on a fresh socket */
        char dest[1024];
        if (rupx_sam_hello(fd, PROXY_TIMEOUT_MS) || rupx_sam_lookup(fd, host, dest, sizeof dest, PROXY_TIMEOUT_MS) ||
            rupx_sam_stream_connect(fd, s->sam_id, dest, PROXY_TIMEOUT_MS)) {
            rupx_sock_close(fd);
            return -1;
        }
    }
    set_blocking(fd, 0);
    return fd;
}

/* I2P inbound: keep one socket in STREAM ACCEPT; when a peer arrives it names itself in one line. */
static void sam_accept_step(tcp_state *s) {
    struct pollfd p;
    if (s->sam_accept < 0) {
        int fd = connect_ipv4(&s->proxy, IO_TIMEOUT_MS);
        if (fd < 0) return;
        set_blocking(fd, 1);
        if (rupx_sam_hello(fd, PROXY_TIMEOUT_MS) || rupx_sam_stream_accept(fd, s->sam_id, PROXY_TIMEOUT_MS)) {
            rupx_sock_close(fd);
            return;
        }
        s->sam_accept = fd;
    }
    p.fd = s->sam_accept;
    p.events = POLLIN;
    if (poll(&p, 1, 0) == 1) {
        char line[2048], b32[80];
        if (rupx_read_line(s->sam_accept, line, sizeof line, IO_TIMEOUT_MS) > 0 && rupx_sam_b32(line, b32, sizeof b32) == 0) {
            set_blocking(s->sam_accept, 0);
            if (!add_conn(s, s->sam_accept, b32)) rupx_sock_close(s->sam_accept);
        } else {
            rupx_sock_close(s->sam_accept);
        }
        s->sam_accept = -1; /* open a new accepting socket next time */
    }
}

static int tcp_send(rupx_transport *t, const char *peer, const uint8_t *env, size_t len) {
    tcp_state *s = t->impl;
    conn *c = NULL;
    size_t i, done = 0;
    for (i = 0; i < s->n_conns; i++)
        if (strcmp(s->conns[i].peer, peer) == 0) c = &s->conns[i];
    if (!c) {
        int fd = open_stream(s, peer);
        if (fd < 0) return -RUPX_ERR_IO;
        if (!(c = add_conn(s, fd, peer))) {
            rupx_sock_close(fd);
            return -RUPX_ERR_CAPACITY;
        }
    }
    while (done < len) {
        ssize_t n = send(c->fd, (const void *)(env + done), len - done, SEND_FLAGS);
        if (n > 0) {
            done += (size_t)n;
        } else if (n < 0 && rupx_sock_again() && wait_fd(c->fd, POLLOUT) == 0) {
            continue;
        } else {
            drop_conn(s, (size_t)(c - s->conns));
            return -RUPX_ERR_IO;
        }
    }
    return 0;
}

/* Try to frame one envelope from conn i. Returns >0 bytes delivered, 0 if incomplete,
 * <0 on error; sets *dropped if the connection was closed for a bad envelope. */
static int deliver(rupx_transport *t, size_t i, char *peer_out, size_t peer_cap, uint8_t *buf,
                   size_t cap, int *dropped) {
    tcp_state *s = t->impl;
    conn *c = &s->conns[i];
    uint8_t type;
    const uint8_t *payload;
    size_t plen, used;
    int err = rupx_envelope_decode(s->net, c->buf, c->len, &type, &payload, &plen, &used);
    *dropped = 0;
    if (err == RUPX_ERR_TRUNCATED) return 0;
    if (err != RUPX_OK) {
        t->dropped_bad_envelopes++;
        drop_conn(s, i);
        *dropped = 1;
        return 0;
    }
    snprintf(peer_out, peer_cap, "%s", c->peer);
    if (used > cap) {
        memmove(c->buf, c->buf + used, c->len - used); /* discard it: the caller cannot hold it */
        c->len -= used;
        return -RUPX_ERR_BUFFER_FULL;
    }
    memcpy(buf, c->buf, used);
    memmove(c->buf, c->buf + used, c->len - used);
    c->len -= used;
    return (int)used;
}

static int frame_any(rupx_transport *t, char *peer_out, size_t peer_cap, uint8_t *buf, size_t cap) {
    tcp_state *s = t->impl;
    size_t k;
    for (k = 0; k < s->n_conns; k++) {
        size_t i = (s->rr + k) % s->n_conns;
        int dropped, n = deliver(t, i, peer_out, peer_cap, buf, cap, &dropped);
        if (dropped) {
            k--; /* the array shrank; revisit this slot */
            if (s->n_conns == 0) break;
            continue;
        }
        if (n != 0) {
            s->rr = i + 1;
            return n;
        }
    }
    return 0;
}

static int tcp_recv(rupx_transport *t, char *peer_out, size_t peer_cap, uint8_t *buf, size_t cap) {
    tcp_state *s = t->impl;
    struct pollfd fds[MAX_CONNS];
    size_t i, nfds;
    int n;

    if ((n = frame_any(t, peer_out, peer_cap, buf, cap)) != 0) return n;
    if (s->mode == MODE_SAM) sam_accept_step(s);
    rupx_pt_drain(&s->pt);

    /* Accept new peers. */
    if (s->listen_fd >= 0) {
        for (;;) {
            struct sockaddr_in a;
            socklen_t alen = sizeof a;
            char name[RUPX_ADDR_MAX];
            int fd = accept(s->listen_fd, (struct sockaddr *)&a, &alen);
            if (fd < 0) break;
            set_nonblocking(fd);
            format_addr(&a, name, sizeof name);
            if (!add_conn(s, fd, name)) rupx_sock_close(fd);
        }
    }

    /* Read whatever is available. */
    nfds = s->n_conns;
    for (i = 0; i < nfds; i++) {
        fds[i].fd = s->conns[i].fd;
        fds[i].events = POLLIN;
        fds[i].revents = 0;
    }
    if (nfds == 0 || poll(fds, (nfds_t)nfds, 0) <= 0) return 0;
    for (i = nfds; i-- > 0;) {
        conn *c = &s->conns[i];
        ssize_t r;
        if (!(fds[i].revents & (POLLIN | POLLHUP | POLLERR))) continue;
        if (c->cap - c->len < READ_CHUNK && c->cap < MAX_FRAME + READ_CHUNK) {
            size_t ncap = c->cap ? c->cap * 2 : READ_CHUNK * 2;
            uint8_t *nb;
            if (ncap > MAX_FRAME + READ_CHUNK) ncap = MAX_FRAME + READ_CHUNK;
            if (!(nb = realloc(c->buf, ncap))) {
                drop_conn(s, i);
                continue;
            }
            c->buf = nb;
            c->cap = ncap;
        }
        r = rupx_sock_read(c->fd, c->buf + c->len, c->cap - c->len);
        if (r > 0)
            c->len += (size_t)r;
        else if (r == 0 || !rupx_sock_again())
            drop_conn(s, i);
    }
    return frame_any(t, peer_out, peer_cap, buf, cap);
}

static void tcp_close(rupx_transport *t) {
    tcp_state *s = t->impl;
    if (!s) return;
    while (s->n_conns) drop_conn(s, s->n_conns - 1);
    if (s->listen_fd >= 0) rupx_sock_close(s->listen_fd);
    if (s->sam_accept >= 0) rupx_sock_close(s->sam_accept);
    if (s->sam_ctl >= 0) rupx_sock_close(s->sam_ctl);
    rupx_pt_stop(&s->pt);
    free(s);
    t->impl = NULL;
}

const rupx_transport_ops rupx_tcp_ops = {tcp_caps, tcp_open, tcp_send, tcp_recv, tcp_close};

uint16_t rupx_tcp_listen_port(const rupx_transport *t) {
    const tcp_state *s = t->impl;
    return s ? s->port : 0;
}
