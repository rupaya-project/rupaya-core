/* T090-T093: the TCP plugin's Tor (SOCKS5), pluggable-transport and I2P (SAM) connectors, and the
 * LAN multicast transport. Mock SOCKS5 and SAM servers run in threads and splice each accepted
 * stream to a real TCP listener, so envelopes cross the whole path. */
#define _POSIX_C_SOURCE 200809L
#define _DARWIN_C_SOURCE
#ifndef _DEFAULT_SOURCE /* the build defines it on Linux */
#define _DEFAULT_SOURCE
#endif
#include "rupx/envelope.h"
#include "rupx/error.h"
#include "rupx/lan.h"
#include "rupx/proxy.h"
#include "rupx/tcp.h"
#include "rupx_test.h"

#include <arpa/inet.h>
#include <netinet/in.h>
#include <poll.h>
#include <pthread.h>
#include <stdlib.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

static uint8_t env[256], got[256];
static uint16_t target_port, inbound_port;
static int inbound_fd;

/* What the mocks saw. */
static char seen_host[300], seen_user[300], seen_lookup[300];
static int seen_port, seen_plen = -1, seen_pass0 = -1, seen_connect_ok;

/* A valid I2P destination (391 bytes, I2P base64) and its b32 name, from Python's base64/hashlib. */
static const char *DEST =
    "AwoRGB8mLTQ7QklQV15lbHN6gYiPlp2kq7K5wMfO1dzj6vH4~wYNFBsiKTA3PkVMU1phaG92fYSLkpmgp661vMPK0djf5u30-wIJEBce"
    "JSwzOkFIT1ZdZGtyeYCHjpWco6qxuL~GzdTb4unw9~4FDBMaISgvNj1ES1JZYGdudXyDipGYn6attLvCydDX3uXs8~oBCA8WHSQrMjlA"
    "R05VXGNqcXh~ho2Um6KpsLe-xczT2uHo7~b9BAsSGSAnLjU8Q0pRWF9mbXR7gomQl56lrLO6wcjP1t3k6~L5AAcOFRwjKjE4P0ZNVFti"
    "aXB3foWMk5qhqK-2vcTL0tng5-71~AMKERgfJi00O0JJUFdeZWxzeoGIj5adpKuyucDHztXc4-rx-P8GDRQbIikwNz5FTFNaYWhvdn2E"
    "i5KZoKeutbzDytHY3-bt9PsCCRAXHiUsMzpBSE9WXWRrcnmAh46VnKOqsbi~xs3U2-Lp8Pf-BQwTGiEoLzY9REtSWWBnbnV8g4qRmJ-m"
    "rQ==";
static const char *DEST_B32 = "5bgxowoy22bbmm2dsgwunjqm7powkq5oruajpt3eafvwisxp4d2a.b32.i2p";

static int listen_on(uint16_t *port) {
    struct sockaddr_in a;
    socklen_t l = sizeof a;
    int fd = socket(AF_INET, SOCK_STREAM, 0), one = 1;
    setsockopt(fd, SOL_SOCKET, SO_REUSEADDR, &one, sizeof one);
    memset(&a, 0, sizeof a);
    a.sin_family = AF_INET;
    a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    bind(fd, (struct sockaddr *)&a, sizeof a);
    listen(fd, 16);
    getsockname(fd, (struct sockaddr *)&a, &l);
    *port = ntohs(a.sin_port);
    return fd;
}

static int dial(uint16_t port) {
    struct sockaddr_in a;
    int fd = socket(AF_INET, SOCK_STREAM, 0);
    memset(&a, 0, sizeof a);
    a.sin_family = AF_INET;
    a.sin_port = htons(port);
    a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    return connect(fd, (struct sockaddr *)&a, sizeof a) == 0 ? fd : (close(fd), -1);
}

static int read_n(int fd, void *buf, size_t n) {
    size_t g = 0;
    while (g < n) {
        ssize_t r = read(fd, (uint8_t *)buf + g, n - g);
        if (r <= 0) return -1;
        g += (size_t)r;
    }
    return 0;
}

static void say(int fd, const char *s) {
    if (write(fd, s, strlen(s)) < 0) return;
}

static void splice_fds(int a, int b) {
    uint8_t buf[4096];
    for (;;) {
        struct pollfd p[2] = {{a, POLLIN, 0}, {b, POLLIN, 0}};
        int i;
        if (poll(p, 2, -1) <= 0) break;
        for (i = 0; i < 2; i++)
            if (p[i].revents) {
                ssize_t r = read(p[i].fd, buf, sizeof buf);
                if (r <= 0 || write(p[1 - i].fd, buf, (size_t)r) != r) goto done;
            }
    }
done:
    close(a);
    close(b);
}

static void *socks_conn(void *arg) {
    int fd = (int)(intptr_t)arg, t;
    uint8_t h[4], m[255], l, buf[256];
    if (read_n(fd, h, 2) || read_n(fd, m, h[1])) return NULL;
    h[0] = 5;
    h[1] = memchr(m, 2, h[1]) ? 2 : 0;
    if (write(fd, h, 2) != 2) return NULL;
    if (h[1] == 2) { /* RFC 1929 */
        if (read_n(fd, h, 2) || read_n(fd, buf, h[1])) return NULL;
        memcpy(seen_user, buf, h[1]);
        seen_user[h[1]] = '\0';
        if (read_n(fd, &l, 1) || read_n(fd, buf, l)) return NULL;
        seen_plen = l;
        seen_pass0 = l ? buf[0] : -1;
        h[0] = 1;
        h[1] = 0;
        if (write(fd, h, 2) != 2) return NULL;
    }
    if (read_n(fd, h, 4) || h[3] != 3 || read_n(fd, &l, 1) || read_n(fd, buf, (size_t)l + 2)) return NULL;
    memcpy(seen_host, buf, l);
    seen_host[l] = '\0';
    seen_port = buf[l] << 8 | buf[l + 1];
    if (write(fd, "\x05\x00\x00\x01\x00\x00\x00\x00\x00\x00", 10) != 10 || (t = dial(target_port)) < 0) return NULL;
    splice_fds(fd, t);
    return NULL;
}

static void *sam_conn(void *arg) {
    int fd = (int)(intptr_t)arg, t;
    char line[2048], out[2400];
    if (rupx_read_line(fd, line, sizeof line, 5000) < 0 || strncmp(line, "HELLO VERSION", 13) != 0) return NULL;
    say(fd, "HELLO REPLY RESULT=OK VERSION=3.1\n");
    while (rupx_read_line(fd, line, sizeof line, -1) >= 0) {
        if (strncmp(line, "SESSION CREATE STYLE=STREAM ID=", 31) == 0) {
            say(fd, "SESSION STATUS RESULT=OK DESTINATION=PRIVATEKEYBLOB\n"); /* stay open, like a real session */
        } else if (strncmp(line, "NAMING LOOKUP NAME=", 19) == 0) {
            snprintf(seen_lookup, sizeof seen_lookup, "%s", line + 19);
            snprintf(out, sizeof out, "NAMING REPLY RESULT=OK NAME=%s VALUE=%s\n", seen_lookup, DEST);
            say(fd, out);
        } else if (strncmp(line, "STREAM CONNECT ", 15) == 0) {
            seen_connect_ok = strstr(line, DEST) != NULL;
            say(fd, "STREAM STATUS RESULT=OK\n");
            if ((t = dial(target_port)) >= 0) splice_fds(fd, t);
            return NULL;
        } else if (strncmp(line, "STREAM ACCEPT ", 14) == 0) {
            say(fd, "STREAM STATUS RESULT=OK\n");
            if ((t = accept(inbound_fd, NULL, NULL)) < 0) return NULL;
            snprintf(out, sizeof out, "%s FROM_PORT=0 TO_PORT=0\n", DEST);
            say(fd, out);
            splice_fds(fd, t);
            return NULL;
        }
    }
    return NULL;
}

static void *acceptor(void *arg) {
    int lfd = ((int *)arg)[0], kind = ((int *)arg)[1];
    for (;;) {
        pthread_t th;
        int fd = accept(lfd, NULL, NULL);
        if (fd < 0) break;
        pthread_create(&th, NULL, kind ? sam_conn : socks_conn, (void *)(intptr_t)fd);
        pthread_detach(th);
    }
    return NULL;
}

static uint16_t start_mock(int kind) {
    static int args[2][2];
    pthread_t th;
    uint16_t port;
    args[kind][0] = listen_on(&port);
    args[kind][1] = kind;
    pthread_create(&th, NULL, acceptor, args[kind]);
    pthread_detach(th);
    return port;
}

static int recv_wait(rupx_transport *t, char *peer, size_t cap, int secs) {
    int i, n;
    for (i = 0; i < secs * 1000; i++) {
        struct timespec ts = {0, 1000000};
        if ((n = t->ops->recv(t, peer, cap, got, sizeof got)) != 0) return n;
        nanosleep(&ts, NULL);
    }
    return 0;
}

static size_t make_env(uint8_t fill) {
    uint8_t payload[8];
    rupx_writer w;
    memset(payload, fill, sizeof payload);
    rupx_writer_init(&w, env, sizeof env);
    rupx_envelope_encode(&w, RUPX_NET_REGTEST, RUPX_MSG_PING, payload, sizeof payload);
    return w.len;
}

static rupx_transport target = {&rupx_tcp_ops, NULL, 0};

RUPX_TEST(test_tor_onion_unresolved) {
    rupx_transport c = {&rupx_tcp_ops, NULL, 0};
    char cfg[96], peer[RUPX_ADDR_MAX];
    const char *onion = "rupxtestabcdefghijklmnopqrstuvwxyz234567abcdefghijklmnopq.onion:7865";
    size_t len = make_env(0x11);
    snprintf(cfg, sizeof cfg, "net=regtest;proxy=127.0.0.1:%u", start_mock(0));
    RUPX_CHECK_EQ_INT(c.ops->open(&c, cfg), 0);
    RUPX_CHECK(strcmp(c.ops->caps(&c).name, "tor") == 0);
    RUPX_CHECK_EQ_INT(c.ops->send(&c, onion, env, len), 0);
    RUPX_CHECK_EQ_INT(recv_wait(&target, peer, sizeof peer, 5), (int)len);
    /* The name reached the proxy as a name: nothing was resolved locally. */
    RUPX_CHECK(strcmp(seen_host, "rupxtestabcdefghijklmnopqrstuvwxyz234567abcdefghijklmnopq.onion") == 0);
    RUPX_CHECK_EQ_INT(seen_port, 7865);
    RUPX_CHECK_EQ_INT(seen_plen, -1); /* no credentials offered */
    /* The reply comes back on the same stream, addressed by the onion name. */
    len = make_env(0x22);
    RUPX_CHECK_EQ_INT(target.ops->send(&target, peer, env, len), 0);
    RUPX_CHECK_EQ_INT(recv_wait(&c, peer, sizeof peer, 5), (int)len);
    RUPX_CHECK(strcmp(peer, onion) == 0);
    c.ops->close(&c);
}

RUPX_TEST(test_pluggable_transport) {
    rupx_transport c = {&rupx_tcp_ops, NULL, 0};
    char dir[256], script[300], cfg[700], peer[RUPX_ADDR_MAX];
    size_t len = make_env(0x33);
    uint16_t sp = start_mock(0);
    FILE *f;
    snprintf(dir, sizeof dir, "%s/rupx_pt_%d", getenv("TMPDIR") ? getenv("TMPDIR") : "/tmp", (int)getpid());
    mkdir(dir, 0700);
    snprintf(script, sizeof script, "%s/fake-obfs4", dir);
    f = fopen(script, "w");
    /* A PT 1.0 client: checks the environment it is given, reports a SOCKS5 port, waits for stdin EOF. */
    fprintf(f, "#!/bin/sh\n[ \"$TOR_PT_MANAGED_TRANSPORT_VER\" = 1 ] || { echo VERSION-ERROR no-version; exit 1; }\n"
               "[ \"$TOR_PT_CLIENT_TRANSPORTS\" = obfs4 ] || { echo ENV-ERROR wrong; exit 1; }\n"
               "echo VERSION 1\necho 'CMETHOD obfs4 socks5 127.0.0.1:%u'\necho CMETHODS DONE\ncat >/dev/null\n", sp);
    fclose(f);
    chmod(script, 0700);
    snprintf(cfg, sizeof cfg, "net=regtest;pt=%s;ptmethod=obfs4;ptstate=%s", script, dir);
    seen_plen = -1;
    RUPX_CHECK_EQ_INT(c.ops->open(&c, cfg), 0);
    RUPX_CHECK(strcmp(c.ops->caps(&c).name, "pt-obfs4") == 0);
    RUPX_CHECK_EQ_INT(c.ops->send(&c, "203.0.113.5:443#cert=AbC/x+y;iat-mode=0", env, len), 0);
    RUPX_CHECK_EQ_INT(recv_wait(&target, peer, sizeof peer, 5), (int)len);
    RUPX_CHECK(strcmp(seen_host, "203.0.113.5") == 0);
    RUPX_CHECK_EQ_INT(seen_port, 443);
    /* PT 1.0: bridge arguments in the username, a single NUL as the password. */
    RUPX_CHECK(strcmp(seen_user, "cert=AbC/x+y;iat-mode=0") == 0);
    RUPX_CHECK_EQ_INT(seen_plen, 1);
    RUPX_CHECK_EQ_INT(seen_pass0, 0);
    c.ops->close(&c); /* stops the PT */
    snprintf(cfg, sizeof cfg, "rm -rf '%s'", dir);
    RUPX_CHECK_EQ_INT(system(cfg), 0);
}

RUPX_TEST(test_i2p_sam) {
    rupx_transport c = {&rupx_tcp_ops, NULL, 0}, remote = {&rupx_tcp_ops, NULL, 0};
    char cfg[96], peer[RUPX_ADDR_MAX], to_inbound[32];
    size_t len = make_env(0x44);
    int n = 0, i;
    inbound_fd = listen_on(&inbound_port);
    snprintf(cfg, sizeof cfg, "net=regtest;sam=127.0.0.1:%u;samid=t1", start_mock(1));
    RUPX_CHECK_EQ_INT(c.ops->open(&c, cfg), 0);
    RUPX_CHECK(strcmp(c.ops->caps(&c).name, "i2p") == 0);
    /* Outbound: name lookup through the bridge, then STREAM CONNECT to the destination it returned. */
    RUPX_CHECK_EQ_INT(c.ops->send(&c, "somepeer.b32.i2p", env, len), 0);
    RUPX_CHECK_EQ_INT(recv_wait(&target, peer, sizeof peer, 5), (int)len);
    RUPX_CHECK(strcmp(seen_lookup, "somepeer.b32.i2p") == 0);
    RUPX_CHECK(seen_connect_ok);
    /* Inbound: a peer reaches our destination; it is named by its own b32 address. */
    RUPX_CHECK_EQ_INT(remote.ops->open(&remote, "net=regtest"), 0);
    snprintf(to_inbound, sizeof to_inbound, "127.0.0.1:%u", inbound_port);
    for (i = 0; i < 50 && n == 0; i++) { /* the accept socket opens on the first recv call */
        if (i == 1) RUPX_CHECK_EQ_INT(remote.ops->send(&remote, to_inbound, env, len), 0);
        n = recv_wait(&c, peer, sizeof peer, 1);
    }
    RUPX_CHECK_EQ_INT(n, (int)len);
    RUPX_CHECK(strcmp(peer, DEST_B32) == 0);
    len = make_env(0x55);
    RUPX_CHECK_EQ_INT(c.ops->send(&c, peer, env, len), 0);
    RUPX_CHECK_EQ_INT(recv_wait(&remote, peer, sizeof peer, 5), (int)len);
    remote.ops->close(&remote);
    c.ops->close(&c);
}

RUPX_TEST(test_sam_b32) {
    char line[700], out[80];
    snprintf(line, sizeof line, "%s FROM_PORT=0", DEST);
    RUPX_CHECK_EQ_INT(rupx_sam_b32(line, out, sizeof out), RUPX_OK);
    RUPX_CHECK(strcmp(out, DEST_B32) == 0);
    RUPX_CHECK(rupx_sam_b32("not*base64", out, sizeof out) != RUPX_OK);
}

RUPX_TEST(test_lan_discovery) {
    rupx_transport a = {&rupx_lan_ops, NULL, 0}, b = {&rupx_lan_ops, NULL, 0};
    rupx_transport *dialer = NULL, *other = NULL;
    char cfg[128], addr[RUPX_ADDR_MAX], peer[RUPX_ADDR_MAX];
    size_t len = make_env(0x66);
    int i, ra, rb;
    if (getenv("RUPX_TEST_NO_MULTICAST")) { /* shortcut: GitHub's macOS VMs never deliver multicast; CI sets this there */
        fprintf(stderr, "  skip: RUPX_TEST_NO_MULTICAST is set\n");
        return;
    }
    snprintf(cfg, sizeof cfg, "net=regtest;listen=0.0.0.0:0;group=239.255.82.88:%d", 20000 + (int)(getpid() % 20000));
    ra = a.ops->open(&a, cfg);
    rb = b.ops->open(&b, cfg);
    if (ra || rb) { /* no multicast on this host (some CI sandboxes): nothing to test */
        fprintf(stderr, "  skip: multicast unavailable (%d, %d)\n", ra, rb);
        if (a.impl) a.ops->close(&a);
        if (b.impl) b.ops->close(&b);
        return;
    }
    RUPX_CHECK(strcmp(a.ops->caps(&a).name, "lan") == 0);
    /* Beacons go out on open and every 10 s; exactly one side (smaller nonce) queues the other. */
    for (i = 0; i < 1300 && !dialer; i++) {
        struct timespec ts = {0, 10000000};
        a.ops->recv(&a, peer, sizeof peer, got, sizeof got);
        b.ops->recv(&b, peer, sizeof peer, got, sizeof got);
        if (rupx_lan_next_peer(&a, addr, sizeof addr)) dialer = &a, other = &b;
        else if (rupx_lan_next_peer(&b, addr, sizeof addr)) dialer = &b, other = &a;
        nanosleep(&ts, NULL);
    }
    RUPX_CHECK(dialer != NULL);
    if (dialer) {
        RUPX_CHECK_EQ_INT(dialer->ops->send(dialer, addr, env, len), 0);
        RUPX_CHECK_EQ_INT(recv_wait(other, peer, sizeof peer, 5), (int)len);
        RUPX_CHECK(!rupx_lan_next_peer(other, addr, sizeof addr)); /* the other side does not dial back */
    }
    a.ops->close(&a);
    b.ops->close(&b);
}

int main(void) {
    RUPX_CHECK_EQ_INT(target.ops->open(&target, "net=regtest;listen=127.0.0.1:0"), 0);
    target_port = rupx_tcp_listen_port(&target);
    RUPX_RUN(test_tor_onion_unresolved);
    RUPX_RUN(test_pluggable_transport);
    RUPX_RUN(test_i2p_sam);
    RUPX_RUN(test_sam_b32);
    RUPX_RUN(test_lan_discovery);
    target.ops->close(&target);
    return RUPX_TEST_RESULT();
}
