/* PCP (RFC 6887) and NAT-PMP (RFC 6886) port mapping: see natpmp.h. Field offsets below are
 * those of the RFCs' packet diagrams; every multi-byte field is big-endian. */
#define _POSIX_C_SOURCE 200809L
#define _DARWIN_C_SOURCE /* sysctl and sa_len for the macOS route table */
#ifndef _DEFAULT_SOURCE /* the build defines it on Linux */
#define _DEFAULT_SOURCE
#endif
#include "natpmp.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#ifndef _WIN32
#include <arpa/inet.h>
#include <errno.h>
#include <fcntl.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <sys/types.h>
#include <unistd.h>
#endif

#include "rupx/os.h"
#if defined(__APPLE__) || defined(__FreeBSD__) || defined(__OpenBSD__) || defined(__NetBSD__)
#include <net/route.h>
#include <sys/sysctl.h>
#define RUPX_ROUTE_SYSCTL 1
#endif

enum { STAGE_IDLE, STAGE_PCP, STAGE_PMP_ADDR, STAGE_PMP_MAP };

#define PCP_VERSION 2
#define PCP_OP_MAP 1
#define PCP_RESULT_UNSUPP_VERSION 1
#define PCP_LEN 60          /* 24-byte common header + 36-byte MAP body */
#define PMP_OP_ADDR 0
#define PMP_OP_MAP_TCP 2
#define PMP_RESULT_UNSUPP_VERSION 1
#define PROTO_TCP 6

static void put16(uint8_t *p, uint16_t v) { p[0] = (uint8_t)(v >> 8); p[1] = (uint8_t)v; }
static void put32(uint8_t *p, uint32_t v) { put16(p, (uint16_t)(v >> 16)); put16(p + 2, (uint16_t)v); }
static uint16_t get16(const uint8_t *p) { return (uint16_t)(p[0] << 8 | p[1]); }
static uint32_t get32(const uint8_t *p) { return (uint32_t)get16(p) << 16 | get16(p + 2); }

uint64_t rupx_natpmp_now_ms(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint64_t)ts.tv_sec * 1000 + (uint64_t)ts.tv_nsec / 1000000;
}

int rupx_addr_is_private(const char *addr) {
    char host[16];
    size_t hl = strcspn(addr, ":");
    struct in_addr a;
    uint32_t ip;
    if (hl == 0 || hl >= sizeof host || strspn(addr, "0123456789.") != hl) return 0;
    memcpy(host, addr, hl);
    host[hl] = '\0';
    if (inet_pton(AF_INET, host, &a) != 1) return 0;
    ip = ntohl(a.s_addr);
    return (ip >> 24) == 10 || (ip >> 20) == (172u << 4 | 1) || (ip >> 16) == (192u << 8 | 168) || (ip >> 24) == 127 ||
           (ip >> 16) == (169u << 8 | 254) || (ip >> 22) == (100u << 2 | 1) || (ip >> 24) == 0 ||
           (ip >> 28) >= 14 ||                                               /* 224/4 multicast, 240/4 reserved */
           (ip >> 8) == (192u << 16 | 0 << 8 | 0) || (ip >> 8) == (192u << 16 | 0 << 8 | 2) || /* 192.0.0/24, 192.0.2/24 */
           (ip >> 17) == (198u << 7 | 18 >> 1) ||                            /* 198.18/15 benchmarking */
           (ip >> 8) == (198u << 16 | 51u << 8 | 100) || (ip >> 8) == (203u << 16 | 0 << 8 | 113); /* documentation */
}

uint32_t rupx_natpmp_find_gateway(void) {
#if defined(__linux__)
    /* Columns: Iface Destination Gateway Flags ..., addresses as little-endian hex. */
    char line[256];
    uint32_t gw = 0;
    FILE *f = fopen("/proc/net/route", "r");
    if (!f) return 0; /* Android: SELinux denies it to apps */
    while (!gw && fgets(line, sizeof line, f)) {
        char ifname[64];
        unsigned dst, g, flags;
        if (sscanf(line, "%63s %x %x %x", ifname, &dst, &g, &flags) == 4 && dst == 0 && (flags & 2) /* RTF_GATEWAY */)
            gw = (uint32_t)g; /* the kernel prints the in-memory (network order) word */
    }
    fclose(f);
    return gw;
#elif defined(RUPX_ROUTE_SYSCTL)
    int mib[6] = {CTL_NET, PF_ROUTE, 0, AF_INET, NET_RT_FLAGS, RTF_GATEWAY};
    size_t len = 0;
    char *buf, *p;
    uint32_t gw = 0;
    if (sysctl(mib, 6, NULL, &len, NULL, 0) != 0 || len == 0 || !(buf = malloc(len))) return 0;
    if (sysctl(mib, 6, buf, &len, NULL, 0) != 0) { free(buf); return 0; }
    for (p = buf; !gw && p + sizeof(struct rt_msghdr) <= buf + len;) {
        struct rt_msghdr *rtm = (struct rt_msghdr *)(void *)p;
        struct sockaddr *dst = (struct sockaddr *)(rtm + 1), *g;
        if (rtm->rtm_msglen == 0) break;
        if ((rtm->rtm_addrs & (RTA_DST | RTA_GATEWAY)) == (RTA_DST | RTA_GATEWAY) && dst->sa_family == AF_INET &&
            ((struct sockaddr_in *)(void *)dst)->sin_addr.s_addr == 0) {
            /* Socket addresses follow the header, each padded to a 4-byte boundary. */
            size_t step = dst->sa_len ? (size_t)(1 + ((dst->sa_len - 1) | 3)) : 4;
            g = (struct sockaddr *)(void *)((char *)dst + step);
            if (g->sa_family == AF_INET) gw = ((struct sockaddr_in *)(void *)g)->sin_addr.s_addr;
        }
        p += rtm->rtm_msglen;
    }
    free(buf);
    return gw;
#elif defined(_WIN32)
    MIB_IPFORWARDROW r; /* the route Windows would use to reach 0.0.0.0: the default one */
    return GetBestRoute(0, 0, &r) == NO_ERROR ? (uint32_t)r.dwForwardNextHop : 0; /* network order */
#else
    return 0; /* others: no lookup here; name the gateway with -natgw */
#endif
}

static void send_pcp(rupx_natpmp *m, uint32_t lifetime) {
    uint8_t b[PCP_LEN];
    memset(b, 0, sizeof b);
    b[0] = PCP_VERSION;
    b[1] = PCP_OP_MAP; /* R bit 0: a request */
    put32(b + 4, lifetime);
    b[18] = b[19] = 0xff; /* client IP, IPv4-mapped: ::ffff:a.b.c.d */
    memcpy(b + 20, m->client_ip, 4);
    memcpy(b + 24, m->nonce, 12);
    b[36] = PROTO_TCP;
    put16(b + 40, m->port);
    if (lifetime) { /* a renewal suggests what we hold; a delete suggests nothing */
        put16(b + 42, m->ext_port ? m->ext_port : m->port);
        b[54] = b[55] = 0xff; /* ::ffff:0.0.0.0 = no preference, or the address we hold */
        memcpy(b + 56, &m->ext_ip, 4);
    }
    if (send(m->fd, (const void *)b, sizeof b, 0) < 0 && !rupx_sock_again()) m->last_result = -1;
}

/* RFC 6886 §3.6 / RFC 6887 §8.5: the router's epoch must advance at least 7/8 as fast as our
 * clock (2 s slack). If it did not, the router restarted and forgot its mappings. */
static void check_epoch(rupx_natpmp *m, uint32_t epoch, uint64_t now) {
    if (m->epoch_ms) {
        uint64_t expect = (uint64_t)m->epoch + (now - m->epoch_ms) / 1000 * 7 / 8;
        if ((uint64_t)epoch + 2 < expect) m->gen++;
    }
    m->epoch = epoch;
    m->epoch_ms = now;
}

static void set_ext(rupx_natpmp *m, uint32_t ip, uint16_t port) {
    if (ip != m->ext_ip || port != m->ext_port) m->gen++;
    m->ext_ip = ip;
    m->ext_port = port;
}

static void send_pmp_addr(rupx_natpmp *m) {
    uint8_t b[2] = {0, PMP_OP_ADDR};
    if (send(m->fd, (const void *)b, sizeof b, 0) < 0 && !rupx_sock_again()) m->last_result = -1;
}

static void send_pmp_map(rupx_natpmp *m, uint32_t lifetime) {
    uint8_t b[12];
    memset(b, 0, sizeof b);
    b[1] = PMP_OP_MAP_TCP;
    put16(b + 4, m->port);
    put16(b + 6, lifetime ? (m->ext_port ? m->ext_port : m->port) : 0); /* §3.4: a delete names port 0 */
    put32(b + 8, lifetime);
    if (send(m->fd, (const void *)b, sizeof b, 0) < 0 && !rupx_sock_again()) m->last_result = -1;
}

static void begin(rupx_natpmp *m, int stage, uint64_t now) {
    m->stage = stage;
    m->tries = 0;
    m->next_ms = now;
}

static void fail(rupx_natpmp *m, int result, uint64_t now) {
    m->state = RUPX_MAP_FAILED;
    m->stage = STAGE_IDLE;
    m->renewing = 0;
    set_ext(m, 0, 0);
    if (result) m->last_result = result;
    m->next_ms = now + RUPX_NATPMP_RETRY_MS;
}

static void mapped(rupx_natpmp *m, int pcp, uint32_t lifetime, uint64_t now) {
    if (lifetime == 0) { /* a "mapping" that has already ended */
        fail(m, 0, now);
        return;
    }
    m->state = RUPX_MAP_MAPPED;
    m->stage = STAGE_IDLE;
    m->renewing = 0;
    m->pcp = pcp;
    m->last_result = 0;
    m->renew_ms = now + ((uint64_t)lifetime * 500 > RUPX_NATPMP_FLOOR_MS ? (uint64_t)lifetime * 500 : RUPX_NATPMP_FLOOR_MS);
    m->expire_ms = now + (uint64_t)lifetime * 1000;
}

/* PCP's answer to a PCP request: 60 bytes on success, at least the 24-byte header on error. */
static void on_pcp(rupx_natpmp *m, const uint8_t *b, size_t len, uint64_t now) {
    uint8_t result;
    if (len < 24 || b[1] != (0x80 | PCP_OP_MAP) || m->stage != STAGE_PCP) return;
    result = b[3];
    if (result == PCP_RESULT_UNSUPP_VERSION && !m->renewing) {
        begin(m, STAGE_PMP_ADDR, now); /* may come as the bare 24-byte header */
        return;
    }
    /* Not ours unless nonce, protocol and internal port all match (RFC 6887 §11.3), errors too. */
    if (len < PCP_LEN || memcmp(b + 24, m->nonce, 12) != 0 || b[36] != PROTO_TCP || get16(b + 40) != m->port) return;
    check_epoch(m, get32(b + 8), now);
    if (result != 0) {
        fail(m, result, now);
        return;
    }
    {
        uint32_t ip;
        memcpy(&ip, b + 56, 4); /* bytes 44..55 are the ::ffff: prefix of an IPv4 address */
        set_ext(m, ip, get16(b + 42));
    }
    mapped(m, 1, get32(b + 4), now);
}

/* NAT-PMP's answers: 12 bytes for the external address, 16 for a mapping (RFC 6886 §3.2, §3.3). */
static void on_pmp(rupx_natpmp *m, const uint8_t *b, size_t len, uint64_t now) {
    uint16_t result;
    if (m->stage == STAGE_PCP && !m->renewing) { /* a NAT-PMP-only router answering our version 2 */
        begin(m, STAGE_PMP_ADDR, now);
        return;
    }
    if (len < 8) return;
    result = get16(b + 2);
    if (b[1] == 0x80 + PMP_OP_ADDR && m->stage == STAGE_PMP_ADDR && len >= 12) {
        uint32_t ip;
        if (result) { fail(m, result, now); return; }
        check_epoch(m, get32(b + 4), now);
        memcpy(&ip, b + 8, 4);
        set_ext(m, ip, m->ext_port);
        begin(m, STAGE_PMP_MAP, now);
    } else if (b[1] == 0x80 + PMP_OP_MAP_TCP && m->stage == STAGE_PMP_MAP && len >= 16 && get16(b + 8) == m->port) {
        if (result) { fail(m, result, now); return; }
        check_epoch(m, get32(b + 4), now);
        set_ext(m, m->ext_ip, get16(b + 10));
        mapped(m, 0, get32(b + 12), now);
    }
}

int rupx_natpmp_start(rupx_natpmp *m, const char *gateway, uint16_t gw_port, uint16_t port, uint64_t now_ms) {
    struct sockaddr_in a, me;
    socklen_t mlen = sizeof me;
    memset(m, 0, sizeof *m);
    rupx_os_net_init();
    m->fd = -1;
    m->port = port;
    m->lifetime = RUPX_NATPMP_LIFETIME;
    m->gw_port = gw_port ? gw_port : RUPX_NATPMP_PORT;
    if (gateway && gateway[0]) {
        struct in_addr g;
        if (inet_pton(AF_INET, gateway, &g) != 1) {
            fprintf(stderr, "rupxd: -natgw=%s is not an IPv4 address; no port mapping\n", gateway);
            return -1;
        }
        m->gateway = g.s_addr;
    } else if (!(m->gateway = rupx_natpmp_find_gateway())) {
        fprintf(stderr, "rupxd: no default gateway found (name it with -natgw=IP); no port mapping\n");
        return -1;
    }
    memset(&a, 0, sizeof a);
    a.sin_family = AF_INET;
    a.sin_port = htons(m->gw_port);
    a.sin_addr.s_addr = m->gateway;
    /* Connected UDP: the kernel picks our source address and drops datagrams from anyone else. */
    if ((m->fd = socket(AF_INET, SOCK_DGRAM, 0)) < 0) return -1;
    if (connect(m->fd, (struct sockaddr *)&a, sizeof a) != 0 || getsockname(m->fd, (struct sockaddr *)&me, &mlen) != 0 ||
        rupx_sock_nonblock(m->fd, 1) != 0) {
        rupx_sock_close(m->fd);
        m->fd = -1;
        return -1;
    }
    memcpy(m->client_ip, &me.sin_addr.s_addr, 4);
    if (rupx_os_random(m->nonce, sizeof m->nonce)) {
        uint64_t t = now_ms ^ (uint64_t)getpid() << 32;
        memcpy(m->nonce, &t, sizeof t);
    }
    m->state = RUPX_MAP_TRYING;
    begin(m, STAGE_PCP, now_ms);
    return 0;
}

void rupx_natpmp_step(rupx_natpmp *m, uint64_t now) {
    uint8_t b[1100]; /* PCP's largest datagram */
    ssize_t r;
    if (m->fd < 0) return;
    while ((r = recv(m->fd, (void *)b, sizeof b, 0)) > 0) {
        if (r >= 2 && b[0] == PCP_VERSION) on_pcp(m, b, (size_t)r, now);
        else if (r >= 2 && b[0] == 0) on_pmp(m, b, (size_t)r, now);
    }
    if (m->state == RUPX_MAP_MAPPED && now >= m->expire_ms) { /* lost: no renewal came back in time */
        fail(m, 0, now);
        m->next_ms = now + RUPX_NATPMP_FLOOR_MS; /* start over soon, but not in a loop */
    }
    if (m->state == RUPX_MAP_MAPPED && !m->renewing && now >= m->renew_ms) {
        m->renewing = 1;
        begin(m, m->pcp ? STAGE_PCP : STAGE_PMP_ADDR, now); /* NAT-PMP: is the external address still the same? */
    }
    if (m->state == RUPX_MAP_FAILED && now >= m->next_ms) {
        m->state = RUPX_MAP_TRYING;
        begin(m, STAGE_PCP, now);
    }
    if (m->stage == STAGE_IDLE || now < m->next_ms) return;
    if (m->tries == RUPX_NATPMP_TRIES) { /* no answer */
        if (m->stage == STAGE_PCP && !m->renewing) begin(m, STAGE_PMP_ADDR, now); /* maybe it speaks only NAT-PMP */
        else if (m->renewing) { /* the router may be busy: the mapping holds until it expires */
            m->renewing = 0;
            m->stage = STAGE_IDLE;
            m->renew_ms = now + RUPX_NATPMP_FLOOR_MS;
            return;
        } else {
            fail(m, 0, now);
            return;
        }
    }
    if (m->stage == STAGE_PCP) send_pcp(m, m->lifetime);
    else if (m->stage == STAGE_PMP_ADDR) send_pmp_addr(m);
    else send_pmp_map(m, m->lifetime);
    m->next_ms = now + (250u << m->tries); /* RFC 6886 §3.1: 250 ms, doubling */
    m->tries++;
}

void rupx_natpmp_close(rupx_natpmp *m) {
    if (m->fd < 0 || m->state == RUPX_MAP_OFF) return; /* never started (a zeroed struct has fd 0) */
    if (m->state == RUPX_MAP_MAPPED) {
        if (m->pcp) send_pcp(m, 0); /* RFC 6887 §15: same nonce, lifetime 0 */
        else send_pmp_map(m, 0);    /* RFC 6886 §3.4: lifetime 0, external port 0 */
    }
    rupx_sock_close(m->fd);
    m->fd = -1;
    m->state = RUPX_MAP_OFF;
    m->stage = STAGE_IDLE;
}

void rupx_natpmp_external(const rupx_natpmp *m, char *out, unsigned cap) {
    char ip[INET_ADDRSTRLEN];
    struct in_addr a;
    if (!cap) return;
    out[0] = '\0';
    if (m->state != RUPX_MAP_MAPPED || !m->ext_ip || !m->ext_port) return;
    a.s_addr = m->ext_ip;
    inet_ntop(AF_INET, &a, ip, sizeof ip);
    snprintf(out, cap, "%s:%u", ip, m->ext_port);
}
