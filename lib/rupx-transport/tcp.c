/* TCP transport plugin: non-blocking POSIX sockets, envelope framing per SPEC.md §6.1.
 * It frames envelopes (to find message boundaries) but never interprets payloads. */
#if defined(__APPLE__)
#define _DARWIN_C_SOURCE /* SO_NOSIGPIPE */
#else
#define _POSIX_C_SOURCE 200809L
#endif

#include "rupx/tcp.h"

#include <arpa/inet.h>
#include <errno.h>
#include <fcntl.h>
#include <netinet/in.h>
#include <poll.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <unistd.h>

#include "rupx/envelope.h"
#include "rupx/error.h"

#define MAX_CONNS 125          /* shortcut: fixed cap; make configurable with the peer manager (T054) */
#define IO_TIMEOUT_MS 5000
#define READ_CHUNK 65536
#define MAX_FRAME (RUPX_MAX_PAYLOAD + RUPX_ENVELOPE_OVERHEAD)

#ifdef MSG_NOSIGNAL
#define SEND_FLAGS MSG_NOSIGNAL
#else
#define SEND_FLAGS 0
#endif

typedef struct {
    int fd;
    char peer[32];
    uint8_t *buf;
    size_t len, cap;
} conn;

typedef struct {
    rupx_net net;
    int listen_fd;
    uint16_t port;
    conn conns[MAX_CONNS];
    size_t n_conns;
    size_t rr; /* round-robin start for fairness between peers */
} tcp_state;

static rupx_transport_caps tcp_caps(const rupx_transport *t) {
    rupx_transport_caps c;
    (void)t;
    c.name = "tcp";
    c.bandwidth = RUPX_BW_HIGH;
    c.direction = RUPX_DIR_DUPLEX;
    c.latency = RUPX_LAT_LIVE;
    c.max_payload = RUPX_MAX_PAYLOAD;
    return c;
}

static int set_nonblocking(int fd) {
    int flags = fcntl(fd, F_GETFL, 0);
    return flags < 0 ? -1 : fcntl(fd, F_SETFL, flags | O_NONBLOCK);
}

static void no_sigpipe(int fd) {
#ifdef SO_NOSIGPIPE
    int one = 1;
    setsockopt(fd, SOL_SOCKET, SO_NOSIGPIPE, &one, sizeof one);
#else
    (void)fd;
#endif
}

/* shortcut: IPv4 literals only ("a.b.c.d:port"); no DNS by design (FR-025). IPv6 comes with T092. */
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
    close(s->conns[i].fd);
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
    if (!s) return -RUPX_ERR_IO;
    t->impl = s;
    s->listen_fd = -1;
    if (config_value(config, "net", net, sizeof net) != 1) return -RUPX_ERR_BAD_CONFIG;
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
        setsockopt(s->listen_fd, SOL_SOCKET, SO_REUSEADDR, &one, sizeof one);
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

static int tcp_send(rupx_transport *t, const char *peer, const uint8_t *env, size_t len) {
    tcp_state *s = t->impl;
    conn *c = NULL;
    size_t i, done = 0;
    for (i = 0; i < s->n_conns; i++)
        if (strcmp(s->conns[i].peer, peer) == 0) c = &s->conns[i];
    if (!c) {
        struct sockaddr_in a;
        int fd, soerr = 0;
        socklen_t sl = sizeof soerr;
        if (parse_addr(peer, &a) != 0) return -RUPX_ERR_BAD_CONFIG;
        if ((fd = socket(AF_INET, SOCK_STREAM, 0)) < 0) return -RUPX_ERR_IO;
        set_nonblocking(fd);
        if (connect(fd, (struct sockaddr *)&a, sizeof a) != 0 &&
            (errno != EINPROGRESS || wait_fd(fd, POLLOUT) != 0 ||
             getsockopt(fd, SOL_SOCKET, SO_ERROR, &soerr, &sl) != 0 || soerr != 0)) {
            close(fd);
            return -RUPX_ERR_IO;
        }
        if (!(c = add_conn(s, fd, peer))) {
            close(fd);
            return -RUPX_ERR_CAPACITY;
        }
    }
    while (done < len) {
        ssize_t n = send(c->fd, env + done, len - done, SEND_FLAGS);
        if (n > 0) {
            done += (size_t)n;
        } else if (n < 0 && (errno == EAGAIN || errno == EWOULDBLOCK) && wait_fd(c->fd, POLLOUT) == 0) {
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

    /* Accept new peers. */
    if (s->listen_fd >= 0) {
        for (;;) {
            struct sockaddr_in a;
            socklen_t alen = sizeof a;
            char name[32];
            int fd = accept(s->listen_fd, (struct sockaddr *)&a, &alen);
            if (fd < 0) break;
            set_nonblocking(fd);
            format_addr(&a, name, sizeof name);
            if (!add_conn(s, fd, name)) close(fd);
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
        r = read(c->fd, c->buf + c->len, c->cap - c->len);
        if (r > 0)
            c->len += (size_t)r;
        else if (r == 0 || (errno != EAGAIN && errno != EWOULDBLOCK))
            drop_conn(s, i);
    }
    return frame_any(t, peer_out, peer_cap, buf, cap);
}

static void tcp_close(rupx_transport *t) {
    tcp_state *s = t->impl;
    if (!s) return;
    while (s->n_conns) drop_conn(s, s->n_conns - 1);
    if (s->listen_fd >= 0) close(s->listen_fd);
    free(s);
    t->impl = NULL;
}

const rupx_transport_ops rupx_tcp_ops = {tcp_caps, tcp_open, tcp_send, tcp_recv, tcp_close};

uint16_t rupx_tcp_listen_port(const rupx_transport *t) {
    const tcp_state *s = t->impl;
    return s ? s->port : 0;
}
