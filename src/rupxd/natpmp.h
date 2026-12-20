/* Port mapping on the home router with PCP (RFC 6887) and, when the router does not speak it,
 * NAT-PMP (RFC 6886). No UPnP. Written for this node; nothing vendored.
 *
 * It runs inside the node's step loop and never blocks: each call to rupx_natpmp_step sends at
 * most one request and reads whatever reply has arrived. Order: PCP MAP (version 2, with a random
 * 12-byte nonce, suggested external port = our listen port); if the router answers with version 0
 * or UNSUPP_VERSION, or not at all, NAT-PMP: external address (opcode 0), then a TCP mapping
 * (opcode 2). Each request is tried RUPX_NATPMP_TRIES times, waiting 250 ms, then twice as long
 * each time (RFC 6886 §3.1, cut short so a router that never answers costs seconds, not a minute).
 * A mapping is renewed at half its lifetime and deleted (lifetime 0) by rupx_natpmp_close.
 *
 * "mapped" means only that the router said yes. Whether anyone outside can reach us is decided by
 * the node (peers.c): it advertises the address only after a public peer has connected in. */
#ifndef RUPXD_NATPMP_H
#define RUPXD_NATPMP_H

#include <stdint.h>

#define RUPX_NATPMP_PORT 5351      /* the router's port for both protocols */
#define RUPX_NATPMP_LIFETIME 7200  /* seconds asked for (RFC 6886 §3.3 recommends two hours) */
#define RUPX_NATPMP_TRIES 4        /* per request: 250 + 500 + 1000 + 2000 ms */
#define RUPX_NATPMP_RETRY_MS 600000 /* after a failure, start over in 10 minutes */

typedef enum { RUPX_MAP_OFF, RUPX_MAP_TRYING, RUPX_MAP_MAPPED, RUPX_MAP_FAILED } rupx_map_state;

typedef struct {
    int fd;               /* UDP socket connected to the gateway, -1 when off */
    uint32_t gateway;     /* IPv4, network byte order */
    uint16_t gw_port;     /* RUPX_NATPMP_PORT, other only in tests */
    uint16_t port;        /* our TCP listen port: internal port and suggested external port */
    rupx_map_state state;
    int stage;            /* natpmp.c: which request is in flight */
    int tries;
    int renewing;         /* a renewal is in flight; the old mapping still holds until it expires */
    uint64_t next_ms;     /* when to (re)send */
    uint64_t renew_ms;    /* half the lifetime the router granted */
    uint64_t expire_ms;
    uint8_t nonce[12];    /* PCP MAP nonce, the same for renewals and the delete */
    uint8_t client_ip[4]; /* our address as the gateway sees it (PCP's client IP field) */
    uint32_t ext_ip;      /* network byte order, 0 until known */
    uint16_t ext_port;
    uint32_t epoch;       /* the router's seconds-since-start, from the last reply */
    int pcp;              /* 1 when the mapping came from PCP, 0 from NAT-PMP */
    int last_result;      /* the last non-zero result code, for the RPC */
} rupx_natpmp;

/* Start mapping TCP `port` through `gateway` ("a.b.c.d"; NULL or "" to find it). Returns 0, or -1
 * when there is no gateway to ask (state stays OFF and the reason goes to stderr). */
int rupx_natpmp_start(rupx_natpmp *m, const char *gateway, uint16_t gw_port, uint16_t port, uint64_t now_ms);
/* Drive the exchange; cheap when nothing is due. */
void rupx_natpmp_step(rupx_natpmp *m, uint64_t now_ms);
/* Delete the mapping (one lifetime-0 request, not waited for) and close the socket. */
void rupx_natpmp_close(rupx_natpmp *m);
/* The default IPv4 gateway: Linux /proc/net/route, macOS/BSD the routing sysctl. 0 if unknown
 * (other systems, or Android, where SELinux hides the route table: the app passes -natgw). */
uint32_t rupx_natpmp_find_gateway(void);
/* "ip:port" of the mapping, or "" when not mapped. */
void rupx_natpmp_external(const rupx_natpmp *m, char *out, unsigned cap);
/* Milliseconds on a clock that never jumps. */
uint64_t rupx_natpmp_now_ms(void);
/* 1 if a dotted IPv4 (with or without ":port") is private, loopback, link-local or CGNAT
 * (10/8, 172.16/12, 192.168/16, 127/8, 169.254/16, 100.64/10, 0/8). 0 for public and for
 * anything that is not an IPv4 literal (onion, i2p). */
int rupx_addr_is_private(const char *addr);

#endif
