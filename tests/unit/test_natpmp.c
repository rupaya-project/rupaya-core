/* PCP (RFC 6887) and NAT-PMP (RFC 6886) mapping against a fake gateway on 127.0.0.1: success
 * through PCP, fallback to NAT-PMP, refusal, no answer at all, renewal at half the lifetime, a
 * mapping lost when its renewal goes unanswered, and the delete (lifetime 0) on close. Time is
 * passed in, so nothing here sleeps. */
#define _POSIX_C_SOURCE 200809L
#include "natpmp.h"
#include "rupx_test.h"

#include <arpa/inet.h>
#include <fcntl.h>
#include <netinet/in.h>
#include <poll.h>
#include <sys/socket.h>
#include <unistd.h>

static int gw = -1, client_fd = -1;
static uint16_t gw_port;
static struct sockaddr_in client; /* where the last request came from */
static socklen_t client_len;

static void put16(uint8_t *p, uint16_t v) { p[0] = (uint8_t)(v >> 8); p[1] = (uint8_t)v; }
static void put32(uint8_t *p, uint32_t v) { put16(p, (uint16_t)(v >> 16)); put16(p + 2, (uint16_t)v); }
static uint16_t get16(const uint8_t *p) { return (uint16_t)(p[0] << 8 | p[1]); }
static uint32_t get32(const uint8_t *p) { return (uint32_t)get16(p) << 16 | get16(p + 2); }

/* The next request the gateway got, or 0 if none is waiting. */
static int gw_recv(uint8_t *b, size_t cap) {
    ssize_t r;
    struct pollfd p = {0};
    p.fd = gw;
    p.events = POLLIN;
    poll(&p, 1, 200); /* loopback is fast, but give it a moment */
    client_len = sizeof client;
    r = recvfrom(gw, b, cap, 0, (struct sockaddr *)&client, &client_len);
    return r < 0 ? 0 : (int)r;
}

static void gw_send(const uint8_t *b, size_t len) {
    struct pollfd p = {0};
    sendto(gw, b, len, 0, (struct sockaddr *)&client, client_len);
    p.fd = client_fd; /* wait until the client can read it, so its next step sees the answer */
    p.events = POLLIN;
    poll(&p, 1, 1000);
}

static int drain(void) {
    uint8_t b[1100];
    int n = 0;
    while (gw_recv(b, sizeof b)) n++;
    return n;
}

/* A PCP MAP success answer to request q (RFC 6887 §7.2, §11.1). */
static void pcp_answer(const uint8_t *q, uint8_t result, uint32_t lifetime, const char *ext_ip, uint16_t ext_port) {
    uint8_t a[60];
    struct in_addr ip;
    memset(a, 0, sizeof a);
    a[0] = 2;
    a[1] = 0x80 | 1; /* R = response, opcode MAP */
    a[3] = result;
    put32(a + 4, lifetime);
    put32(a + 8, 100); /* epoch */
    memcpy(a + 24, q + 24, 12); /* nonce */
    a[36] = 6;
    memcpy(a + 40, q + 40, 2); /* internal port */
    put16(a + 42, ext_port);
    a[54] = a[55] = 0xff;
    inet_pton(AF_INET, ext_ip, &ip);
    memcpy(a + 56, &ip, 4);
    gw_send(a, result ? 24 : sizeof a); /* an error answer may carry only the common header */
}

static void start(rupx_natpmp *m, uint64_t t) {
    drain();
    RUPX_CHECK_EQ_INT(rupx_natpmp_start(m, "127.0.0.1", gw_port, 17865, t), 0);
    client_fd = m->fd;
    RUPX_CHECK_EQ_INT(m->state, RUPX_MAP_TRYING);
}

RUPX_TEST(test_pcp_map_renew_delete) {
    rupx_natpmp m;
    uint8_t q[1100], nonce[12];
    char ext[32];
    int n;
    start(&m, 0);
    rupx_natpmp_step(&m, 0);
    n = gw_recv(q, sizeof q);
    /* The request, field by field (RFC 6887 §7.1 common header, §11.1 MAP). */
    RUPX_CHECK_EQ_INT(n, 60);
    RUPX_CHECK_EQ_INT(q[0], 2);          /* version */
    RUPX_CHECK_EQ_INT(q[1], 1);          /* R = 0, opcode MAP */
    RUPX_CHECK_EQ_INT(get32(q + 4), RUPX_NATPMP_LIFETIME);
    RUPX_CHECK(q[18] == 0xff && q[19] == 0xff && q[20] == 127 && q[23] == 1); /* client ::ffff:127.0.0.1 */
    RUPX_CHECK_EQ_INT(q[36], 6);         /* TCP */
    RUPX_CHECK_EQ_INT(get16(q + 40), 17865); /* internal port */
    RUPX_CHECK_EQ_INT(get16(q + 42), 17865); /* suggested external port */
    memcpy(nonce, q + 24, 12);
    pcp_answer(q, 0, 4, "203.0.113.5", 17865);
    rupx_natpmp_step(&m, 1);
    RUPX_CHECK_EQ_INT(m.state, RUPX_MAP_MAPPED);
    RUPX_CHECK_EQ_INT(m.pcp, 1);
    RUPX_CHECK_EQ_INT(m.epoch, 100);
    rupx_natpmp_external(&m, ext, sizeof ext);
    RUPX_CHECK(strcmp(ext, "203.0.113.5:17865") == 0);

    /* Renewal at half the 4 s lifetime, same nonce. */
    rupx_natpmp_step(&m, 1999);
    RUPX_CHECK_EQ_INT(drain(), 0);
    rupx_natpmp_step(&m, 2001);
    RUPX_CHECK_EQ_INT(gw_recv(q, sizeof q), 60);
    RUPX_CHECK_EQ_BYTES(q + 24, nonce, 12);
    RUPX_CHECK_EQ_INT(get16(q + 42), 17865);
    RUPX_CHECK_EQ_INT(m.state, RUPX_MAP_MAPPED); /* still holds while the renewal is out */
    pcp_answer(q, 0, 4, "203.0.113.5", 17865);
    rupx_natpmp_step(&m, 2002);
    RUPX_CHECK_EQ_INT(m.state, RUPX_MAP_MAPPED);
    RUPX_CHECK_EQ_INT(m.expire_ms, 6002);
    rupx_natpmp_step(&m, 5000); /* past the old expiry, inside the new one */
    RUPX_CHECK_EQ_INT(m.state, RUPX_MAP_MAPPED);

    /* Close deletes it: lifetime 0, same nonce (RFC 6887 §15). */
    drain();
    rupx_natpmp_close(&m);
    RUPX_CHECK_EQ_INT(gw_recv(q, sizeof q), 60);
    RUPX_CHECK_EQ_INT(q[1], 1);
    RUPX_CHECK_EQ_INT(get32(q + 4), 0);
    RUPX_CHECK_EQ_BYTES(q + 24, nonce, 12);
    RUPX_CHECK_EQ_INT(get16(q + 40), 17865);
    RUPX_CHECK_EQ_INT(m.state, RUPX_MAP_OFF);
}

RUPX_TEST(test_natpmp_fallback) {
    rupx_natpmp m;
    uint8_t q[1100], a[16];
    char ext[32];
    start(&m, 0);
    rupx_natpmp_step(&m, 0);
    RUPX_CHECK_EQ_INT(gw_recv(q, sizeof q), 60);
    /* A NAT-PMP-only router: version 0, result 1 UNSUPP_VERSION (RFC 6886 §3.5). */
    memset(a, 0, sizeof a);
    a[1] = 0x80 + 1;
    put16(a + 2, 1);
    gw_send(a, 4);
    rupx_natpmp_step(&m, 1);
    /* External address request: version 0, opcode 0, nothing else (§3.2). */
    RUPX_CHECK_EQ_INT(gw_recv(q, sizeof q), 2);
    RUPX_CHECK(q[0] == 0 && q[1] == 0);
    memset(a, 0, sizeof a);
    a[1] = 128;
    put32(a + 4, 55);
    a[8] = 198; a[9] = 51; a[10] = 100; a[11] = 7;
    gw_send(a, 12);
    rupx_natpmp_step(&m, 2);
    /* Mapping request: version 0, opcode 2 (TCP), reserved, internal, suggested external, lifetime (§3.3). */
    RUPX_CHECK_EQ_INT(gw_recv(q, sizeof q), 12);
    RUPX_CHECK(q[0] == 0 && q[1] == 2 && q[2] == 0 && q[3] == 0);
    RUPX_CHECK_EQ_INT(get16(q + 4), 17865);
    RUPX_CHECK_EQ_INT(get16(q + 6), 17865);
    RUPX_CHECK_EQ_INT(get32(q + 8), RUPX_NATPMP_LIFETIME);
    memset(a, 0, sizeof a);
    a[1] = 130;
    put32(a + 4, 56);
    put16(a + 8, 17865);
    put16(a + 10, 40000); /* the router chose another external port */
    put32(a + 12, 3600);
    gw_send(a, 16);
    rupx_natpmp_step(&m, 3);
    RUPX_CHECK_EQ_INT(m.state, RUPX_MAP_MAPPED);
    RUPX_CHECK_EQ_INT(m.pcp, 0);
    RUPX_CHECK_EQ_INT(m.epoch, 56);
    rupx_natpmp_external(&m, ext, sizeof ext);
    RUPX_CHECK(strcmp(ext, "198.51.100.7:40000") == 0);
    /* Renewal at 1,800 s asks NAT-PMP again for the port it holds. */
    rupx_natpmp_step(&m, 3 + 1800 * 1000);
    RUPX_CHECK_EQ_INT(gw_recv(q, sizeof q), 12);
    RUPX_CHECK_EQ_INT(get16(q + 6), 40000);
    /* Delete: lifetime 0 and external port 0 (§3.4). */
    drain();
    rupx_natpmp_close(&m);
    RUPX_CHECK_EQ_INT(gw_recv(q, sizeof q), 12);
    RUPX_CHECK(q[1] == 2 && get16(q + 4) == 17865 && get16(q + 6) == 0 && get32(q + 8) == 0);
}

RUPX_TEST(test_refused) {
    rupx_natpmp m;
    uint8_t q[1100], a[16];
    char ext[32];
    start(&m, 0);
    rupx_natpmp_step(&m, 0);
    RUPX_CHECK_EQ_INT(gw_recv(q, sizeof q), 60);
    pcp_answer(q, 2, 0, "0.0.0.0", 0); /* NOT_AUTHORIZED */
    rupx_natpmp_step(&m, 1);
    RUPX_CHECK_EQ_INT(m.state, RUPX_MAP_FAILED);
    RUPX_CHECK_EQ_INT(m.last_result, 2);
    rupx_natpmp_external(&m, ext, sizeof ext);
    RUPX_CHECK_EQ_INT(ext[0], 0);
    /* Nothing more is sent until the retry time; a failed mapping is not deleted on close. */
    rupx_natpmp_step(&m, 1000);
    RUPX_CHECK_EQ_INT(drain(), 0);
    rupx_natpmp_close(&m);
    RUPX_CHECK_EQ_INT(drain(), 0);

    /* NAT-PMP refusing the mapping (result 2, not authorized) fails it too. */
    start(&m, 0);
    rupx_natpmp_step(&m, 0);
    gw_recv(q, sizeof q);
    memset(a, 0, sizeof a);
    a[1] = 0x81;
    put16(a + 2, 1);
    gw_send(a, 4);
    rupx_natpmp_step(&m, 1);
    gw_recv(q, sizeof q);
    memset(a, 0, sizeof a);
    a[1] = 128;
    a[8] = 198; a[9] = 51; a[10] = 100; a[11] = 7;
    gw_send(a, 12);
    rupx_natpmp_step(&m, 2);
    RUPX_CHECK_EQ_INT(gw_recv(q, sizeof q), 12);
    memset(a, 0, sizeof a);
    a[1] = 130;
    put16(a + 2, 2);
    put16(a + 8, 17865);
    gw_send(a, 16);
    rupx_natpmp_step(&m, 3);
    RUPX_CHECK_EQ_INT(m.state, RUPX_MAP_FAILED);
    RUPX_CHECK_EQ_INT(m.last_result, 2);
    rupx_natpmp_close(&m);
}

RUPX_TEST(test_timeout_and_retry) {
    rupx_natpmp m;
    static const uint64_t pcp_at[4] = {0, 250, 750, 1750}, pmp_at[4] = {3750, 4000, 4500, 5500};
    uint8_t q[1100];
    int i;
    start(&m, 0);
    for (i = 0; i < 4; i++) { /* 250 ms, doubling (RFC 6886 §3.1) */
        rupx_natpmp_step(&m, pcp_at[i] ? pcp_at[i] - 1 : 0);
        if (i) RUPX_CHECK_EQ_INT(drain(), 0); /* not before its time */
        rupx_natpmp_step(&m, pcp_at[i]);
        RUPX_CHECK_EQ_INT(gw_recv(q, sizeof q), 60);
    }
    for (i = 0; i < 4; i++) { /* then NAT-PMP, in case the router speaks only that */
        rupx_natpmp_step(&m, pmp_at[i]);
        RUPX_CHECK_EQ_INT(gw_recv(q, sizeof q), 2);
        RUPX_CHECK_EQ_INT(m.state, RUPX_MAP_TRYING);
    }
    rupx_natpmp_step(&m, 7500);
    RUPX_CHECK_EQ_INT(m.state, RUPX_MAP_FAILED);
    RUPX_CHECK_EQ_INT(drain(), 0);
    rupx_natpmp_step(&m, 7500 + RUPX_NATPMP_RETRY_MS); /* and starts over ten minutes later */
    RUPX_CHECK_EQ_INT(m.state, RUPX_MAP_TRYING);
    RUPX_CHECK_EQ_INT(gw_recv(q, sizeof q), 60);
    rupx_natpmp_close(&m);
    RUPX_CHECK_EQ_INT(drain(), 0); /* nothing to delete */
}

/* The router stops answering: the renewal times out and the mapping is given up before it lapses. */
RUPX_TEST(test_lost_on_unanswered_renewal) {
    rupx_natpmp m;
    uint8_t q[1100];
    char ext[32];
    start(&m, 0);
    rupx_natpmp_step(&m, 0);
    gw_recv(q, sizeof q);
    pcp_answer(q, 0, 10, "203.0.113.5", 17865);
    rupx_natpmp_step(&m, 1);
    RUPX_CHECK_EQ_INT(m.state, RUPX_MAP_MAPPED);
    rupx_natpmp_step(&m, 5001); /* renew: 5001, 5251, 5751, 6751; given up at 8751 */
    rupx_natpmp_step(&m, 5251);
    rupx_natpmp_step(&m, 5751);
    rupx_natpmp_step(&m, 6751);
    RUPX_CHECK_EQ_INT(m.state, RUPX_MAP_MAPPED);
    RUPX_CHECK_EQ_INT(drain(), 4);
    rupx_natpmp_step(&m, 8751);
    RUPX_CHECK_EQ_INT(m.state, RUPX_MAP_FAILED);
    rupx_natpmp_external(&m, ext, sizeof ext);
    RUPX_CHECK_EQ_INT(ext[0], 0);
    rupx_natpmp_close(&m);
}

RUPX_TEST(test_private_addresses) {
    static const char *const priv[] = {"10.1.2.3:7865", "172.16.0.1", "172.31.255.255:1", "192.168.1.5:7865",
                                       "127.0.0.1:27865", "169.254.9.9:1", "100.64.0.1:7865", "100.127.255.1", "0.0.0.0:1"};
    static const char *const pub[] = {"158.220.94.41:17865", "172.32.0.1:1", "100.128.0.1:1", "192.169.0.1",
                                      "abcdefghijklmnopqrstuvwxyz234567abcdefghijklmnopqrstuvwx.onion:7865", "1.2.3:4", ""};
    size_t i;
    for (i = 0; i < sizeof priv / sizeof *priv; i++) RUPX_CHECK(rupx_addr_is_private(priv[i]));
    for (i = 0; i < sizeof pub / sizeof *pub; i++) RUPX_CHECK(!rupx_addr_is_private(pub[i]));
    { /* no gateway asked, none named: says why, stays off */
        rupx_natpmp m;
        RUPX_CHECK_EQ_INT(rupx_natpmp_start(&m, "not-an-ip", 0, 17865, 0), -1);
        RUPX_CHECK_EQ_INT(m.state, RUPX_MAP_OFF);
        rupx_natpmp_close(&m);
    }
    {
        uint32_t g = rupx_natpmp_find_gateway(); /* may be 0 (no route, sandbox): only show it */
        struct in_addr a;
        char s[16];
        a.s_addr = g;
        inet_ntop(AF_INET, &a, s, sizeof s);
        printf("default gateway: %s\n", g ? s : "(none found)");
    }
}

int main(void) {
    struct sockaddr_in a;
    socklen_t len = sizeof a;
    gw = socket(AF_INET, SOCK_DGRAM, 0);
    memset(&a, 0, sizeof a);
    a.sin_family = AF_INET;
    a.sin_addr.s_addr = htonl(0x7f000001);
    if (gw < 0 || bind(gw, (struct sockaddr *)&a, sizeof a) != 0 || getsockname(gw, (struct sockaddr *)&a, &len) != 0)
        return 1;
    gw_port = ntohs(a.sin_port);
    fcntl(gw, F_SETFL, fcntl(gw, F_GETFL) | O_NONBLOCK);
    RUPX_RUN(test_pcp_map_renew_delete);
    RUPX_RUN(test_natpmp_fallback);
    RUPX_RUN(test_refused);
    RUPX_RUN(test_timeout_and_retry);
    RUPX_RUN(test_lost_on_unanswered_renewal);
    RUPX_RUN(test_private_addresses);
    close(gw);
    return RUPX_TEST_RESULT();
}
