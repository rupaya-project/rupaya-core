/* T049: TCP plugin over loopback — delivery, framing of large and back-to-back envelopes,
 * and dropping a peer that sends garbage. */
#include "rupx/envelope.h"
#include "rupx/error.h"
#include "rupx/tcp.h"
#include "rupx_test.h"

#include <arpa/inet.h>
#include <netinet/in.h>
#include <pthread.h>
#include <sys/socket.h>
#include <time.h>
#include <unistd.h>

static uint8_t env[RUPX_MAX_PAYLOAD + RUPX_ENVELOPE_OVERHEAD], got[RUPX_MAX_PAYLOAD + RUPX_ENVELOPE_OVERHEAD];

/* Poll recv until something arrives or ~5 s pass. */
static int recv_wait(rupx_transport *t, char *peer, size_t peer_cap, uint8_t *buf, size_t cap) {
    int i, n;
    for (i = 0; i < 5000; i++) {
        struct timespec ts = {0, 1000000};
        if ((n = t->ops->recv(t, peer, peer_cap, buf, cap)) != 0) return n;
        nanosleep(&ts, NULL);
    }
    return 0;
}

/* A send larger than the socket buffers waits for the reader, so it runs beside recv_wait. */
typedef struct { rupx_transport *t; const char *peer; size_t len; int rc; } send_job;
static void *send_bg(void *p) {
    send_job *j = p;
    j->rc = j->t->ops->send(j->t, j->peer, env, j->len);
    return NULL;
}

static size_t make_env(uint8_t type, size_t payload_len, uint8_t fill) {
    static uint8_t payload[RUPX_MAX_PAYLOAD];
    rupx_writer w;
    memset(payload, fill, payload_len);
    rupx_writer_init(&w, env, sizeof env);
    rupx_envelope_encode(&w, RUPX_NET_REGTEST, type, payload, payload_len);
    return w.len;
}

RUPX_TEST(test_loopback) {
    rupx_transport a = {&rupx_tcp_ops, NULL, 0}, b = {&rupx_tcp_ops, NULL, 0};
    char peer[64], target[64];
    size_t len;
    int n;
    RUPX_CHECK_EQ_INT(b.ops->open(&b, "net=regtest;listen=127.0.0.1:0"), 0);
    RUPX_CHECK_EQ_INT(a.ops->open(&a, "net=regtest"), 0);
    RUPX_CHECK(rupx_tcp_listen_port(&b) != 0);
    snprintf(target, sizeof target, "127.0.0.1:%u", rupx_tcp_listen_port(&b));

    len = make_env(RUPX_MSG_PING, 8, 0x11);
    RUPX_CHECK_EQ_INT(a.ops->send(&a, target, env, len), 0);
    n = recv_wait(&b, peer, sizeof peer, got, sizeof got);
    RUPX_CHECK_EQ_INT(n, (int)len);
    RUPX_CHECK(n == (int)len && memcmp(got, env, len) == 0);
    RUPX_CHECK(strncmp(peer, "127.0.0.1:", 10) == 0);

    /* Reply on the same connection, addressed by the peer string we were given. */
    len = make_env(RUPX_MSG_PONG, 8, 0x22);
    RUPX_CHECK_EQ_INT(b.ops->send(&b, peer, env, len), 0);
    n = recv_wait(&a, peer, sizeof peer, got, sizeof got);
    RUPX_CHECK_EQ_INT(n, (int)len);

    /* A 1 MiB envelope, then two small ones written back-to-back, arrive intact and in order. */
    len = make_env(RUPX_MSG_BLOCK, 1024 * 1024, 0x33);
    {
        send_job j = {&a, target, len, -1};
        pthread_t th;
        RUPX_CHECK_EQ_INT(pthread_create(&th, NULL, send_bg, &j), 0);
        n = recv_wait(&b, peer, sizeof peer, got, sizeof got);
        pthread_join(th, NULL);
        RUPX_CHECK_EQ_INT(j.rc, 0);
    }
    RUPX_CHECK(n == (int)len && got[len - 5] == 0x33);
    len = make_env(RUPX_MSG_TX, 3, 0x44);
    a.ops->send(&a, target, env, len);
    len = make_env(RUPX_MSG_TX, 3, 0x55);
    a.ops->send(&a, target, env, len);
    n = recv_wait(&b, peer, sizeof peer, got, sizeof got);
    RUPX_CHECK(n > 0 && got[6] == 0x44);
    n = recv_wait(&b, peer, sizeof peer, got, sizeof got);
    RUPX_CHECK(n > 0 && got[6] == 0x55);

    /* A too-small receive buffer is reported, not silently truncated. */
    len = make_env(RUPX_MSG_TX, 100, 0x66);
    a.ops->send(&a, target, env, len);
    n = recv_wait(&b, peer, sizeof peer, got, 10);
    RUPX_CHECK_EQ_INT(n, -RUPX_ERR_BUFFER_FULL);

    a.ops->close(&a);
    b.ops->close(&b);
}

RUPX_TEST(test_garbage_peer_dropped) {
    rupx_transport b = {&rupx_tcp_ops, NULL, 0};
    struct sockaddr_in addr;
    char peer[64];
    int fd, n;
    static const char junk[] = "GET / HTTP/1.1\r\n\r\n";
    RUPX_CHECK_EQ_INT(b.ops->open(&b, "net=regtest;listen=127.0.0.1:0"), 0);
    fd = socket(AF_INET, SOCK_STREAM, 0);
    memset(&addr, 0, sizeof addr);
    addr.sin_family = AF_INET;
    addr.sin_port = htons(rupx_tcp_listen_port(&b));
    addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    RUPX_CHECK_EQ_INT(connect(fd, (struct sockaddr *)&addr, sizeof addr), 0);
    RUPX_CHECK(write(fd, junk, sizeof junk - 1) == (ssize_t)(sizeof junk - 1));
    for (n = 0; n < 5000 && b.dropped_bad_envelopes == 0; n++) {
        struct timespec ts = {0, 1000000};
        RUPX_CHECK_EQ_INT(b.ops->recv(&b, peer, sizeof peer, got, sizeof got), 0); /* nothing delivered */
        nanosleep(&ts, NULL);
    }
    RUPX_CHECK_EQ_INT(b.dropped_bad_envelopes, 1);
    {
        char c;
        ssize_t r = read(fd, &c, 1); /* the transport closed the connection */
        RUPX_CHECK(r == 0 || r < 0);
    }
    close(fd);
    b.ops->close(&b);
}

int main(void) {
    RUPX_RUN(test_loopback);
    RUPX_RUN(test_garbage_peer_dropped);
    return RUPX_TEST_RESULT();
}
