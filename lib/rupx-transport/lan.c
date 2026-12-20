#define _POSIX_C_SOURCE 200809L
#define _DARWIN_C_SOURCE /* SO_REUSEPORT */
#ifndef _DEFAULT_SOURCE /* the build defines it on Linux */
#define _DEFAULT_SOURCE
#endif
#include "rupx/lan.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#ifndef _WIN32
#include <arpa/inet.h>
#include <fcntl.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <unistd.h>
#endif

#include "rupx/os.h"

#include "rupx/error.h"
#include "rupx/tcp.h"

#define BEACON_SECS 10
#define QUEUE_MAX 16

typedef struct {
    rupx_transport inner; /* the TCP plugin carries the envelopes */
    int udp;
    struct sockaddr_in group;
    char net[16];
    unsigned long long nonce;
    time_t last_beacon;
    char queue[QUEUE_MAX][RUPX_ADDR_MAX];
    size_t n_queue;
} lan_state;

static time_t now_mono(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return ts.tv_sec;
}

static int get_value(const char *config, const char *key, char *out, size_t cap) {
    size_t kl = strlen(key);
    const char *p = config;
    while (p && *p) {
        const char *end = strchr(p, ';');
        size_t len = end ? (size_t)(end - p) : strlen(p);
        if (len > kl && strncmp(p, key, kl) == 0 && p[kl] == '=' && len - kl - 1 < cap) {
            memcpy(out, p + kl + 1, len - kl - 1);
            out[len - kl - 1] = '\0';
            return 1;
        }
        p = end ? end + 1 : NULL;
    }
    return 0;
}

static rupx_transport_caps lan_caps(const rupx_transport *t) {
    const lan_state *s = t->impl;
    rupx_transport_caps c = s->inner.ops->caps(&s->inner);
    c.name = "lan";
    return c;
}

static void beacon(lan_state *s) {
    char msg[96];
    int n = snprintf(msg, sizeof msg, "RUPX1 %s %u %016llx", s->net, (unsigned)rupx_tcp_listen_port(&s->inner), s->nonce);
    sendto(s->udp, msg, (size_t)n, 0, (struct sockaddr *)&s->group, sizeof s->group);
    s->last_beacon = now_mono();
}

static int lan_open(rupx_transport *t, const char *config) {
    lan_state *s = calloc(1, sizeof *s);
    char g[64] = "239.255.82.88:7869", ip[48];
    unsigned port;
    int one = 1, err;
    unsigned char ttl = 1, loop = 1;
    struct ip_mreq mr;
    struct sockaddr_in any;
    if (!s) return -RUPX_ERR_IO;
    t->impl = s;
    s->udp = -1;
    s->inner.ops = &rupx_tcp_ops;
    if ((err = rupx_tcp_ops.open(&s->inner, config)) != 0) return err;
    if (get_value(config, "net", s->net, sizeof s->net) != 1 || rupx_tcp_listen_port(&s->inner) == 0)
        return -RUPX_ERR_BAD_CONFIG;
    get_value(config, "group", g, sizeof g);
    if (sscanf(g, "%47[0-9.]:%u", ip, &port) != 2 || port == 0 || port > 65535) return -RUPX_ERR_BAD_CONFIG;
    memset(&s->group, 0, sizeof s->group);
    s->group.sin_family = AF_INET;
    s->group.sin_port = htons((uint16_t)port);
    if (inet_pton(AF_INET, ip, &s->group.sin_addr) != 1 || !IN_MULTICAST(ntohl(s->group.sin_addr.s_addr)))
        return -RUPX_ERR_BAD_CONFIG;
    if (rupx_os_random(&s->nonce, sizeof s->nonce)) /* a nonce, not a key: only breaks connection ties */
        s->nonce = (unsigned long long)getpid() ^ (unsigned long long)time(NULL);
    memset(&any, 0, sizeof any);
    any.sin_family = AF_INET;
    any.sin_port = s->group.sin_port;
    any.sin_addr.s_addr = htonl(INADDR_ANY);
    mr.imr_multiaddr = s->group.sin_addr;
    mr.imr_interface.s_addr = htonl(INADDR_ANY);
    if ((s->udp = socket(AF_INET, SOCK_DGRAM, 0)) < 0 ||
        setsockopt(s->udp, SOL_SOCKET, SO_REUSEADDR, (const void *)&one, sizeof one) != 0 ||
#ifdef SO_REUSEPORT
        setsockopt(s->udp, SOL_SOCKET, SO_REUSEPORT, (const void *)&one, sizeof one) != 0 ||
#endif
        bind(s->udp, (struct sockaddr *)&any, sizeof any) != 0 ||
        setsockopt(s->udp, IPPROTO_IP, IP_ADD_MEMBERSHIP, (const void *)&mr, sizeof mr) != 0)
        return -RUPX_ERR_IO;
    setsockopt(s->udp, IPPROTO_IP, IP_MULTICAST_TTL, (const void *)&ttl, sizeof ttl); /* never leaves the segment */
    setsockopt(s->udp, IPPROTO_IP, IP_MULTICAST_LOOP, (const void *)&loop, sizeof loop);
    rupx_sock_nonblock(s->udp, 1);
    beacon(s);
    return 0;
}

static void hear(lan_state *s) {
    char msg[128], net[16], from[48];
    struct sockaddr_in src;
    socklen_t sl = sizeof src;
    ssize_t n;
    unsigned port;
    unsigned long long nonce;
    while ((n = recvfrom(s->udp, msg, sizeof msg - 1, 0, (struct sockaddr *)&src, &sl)) > 0) {
        msg[n] = '\0';
        sl = sizeof src;
        if (sscanf(msg, "RUPX1 %15s %u %16llx", net, &port, &nonce) != 3 || port == 0 || port > 65535) continue;
        if (strcmp(net, s->net) != 0 || nonce == s->nonce || s->nonce > nonce) continue; /* ours, or theirs to dial */
        if (s->n_queue == QUEUE_MAX || !inet_ntop(AF_INET, &src.sin_addr, from, sizeof from)) continue;
        snprintf(s->queue[s->n_queue++], RUPX_ADDR_MAX, "%s:%u", from, port);
    }
}

int rupx_lan_next_peer(rupx_transport *t, char *out, size_t cap) {
    lan_state *s = t->impl;
    hear(s);
    if (s->n_queue == 0) return 0;
    snprintf(out, cap, "%s", s->queue[0]);
    memmove(s->queue[0], s->queue[1], (--s->n_queue) * sizeof s->queue[0]);
    return 1;
}

static int lan_send(rupx_transport *t, const char *peer, const uint8_t *env, size_t len) {
    lan_state *s = t->impl;
    return s->inner.ops->send(&s->inner, peer, env, len);
}

static int lan_recv(rupx_transport *t, char *peer_out, size_t peer_cap, uint8_t *buf, size_t cap) {
    lan_state *s = t->impl;
    int n;
    if (now_mono() - s->last_beacon >= BEACON_SECS) beacon(s);
    hear(s);
    n = s->inner.ops->recv(&s->inner, peer_out, peer_cap, buf, cap);
    t->dropped_bad_envelopes = s->inner.dropped_bad_envelopes;
    return n;
}

static void lan_close(rupx_transport *t) {
    lan_state *s = t->impl;
    if (!s) return;
    if (s->inner.impl) s->inner.ops->close(&s->inner);
    if (s->udp >= 0) rupx_sock_close(s->udp);
    free(s);
    t->impl = NULL;
}

const rupx_transport_ops rupx_lan_ops = {lan_caps, lan_open, lan_send, lan_recv, lan_close};
