/* T085: a mock TINY, broadcast-only, store-and-forward link (think LoRa or a satellite feed):
 * 256-byte envelopes, one shared channel, a sender side ("dir=tx") and receiver side ("dir=rx").
 * It implements only the plugin contract: nothing in rupx-core or rupx-vm knows it exists. */
#include <stdlib.h>
#include <string.h>

#include "sim.h"

#define TINY_MAX 256

typedef struct frame {
    size_t len;
    uint8_t data[TINY_MAX];
    struct frame *next;
} frame;

static frame *q_head, *q_tail;
unsigned sim_tiny_sent;

static rupx_transport_caps tiny_caps(const rupx_transport *t) {
    rupx_transport_caps c;
    c.name = "tiny";
    c.bandwidth = RUPX_BW_TINY;
    c.direction = (intptr_t)t->impl == 1 ? RUPX_DIR_BCAST_TX : RUPX_DIR_BCAST_RX;
    c.latency = RUPX_LAT_STORE_FORWARD;
    c.max_payload = TINY_MAX;
    return c;
}

static int tiny_open(rupx_transport *t, const char *cfg) {
    t->impl = (void *)(intptr_t)(strcmp(cfg, "dir=tx") == 0 ? 1 : 2);
    return 0;
}

static int tiny_send(rupx_transport *t, const char *peer, const uint8_t *env, size_t len) {
    frame *f;
    (void)peer;
    if ((intptr_t)t->impl != 1 || len > TINY_MAX) return -1; /* physically impossible on this link */
    if (!(f = malloc(sizeof *f))) return -1;
    memcpy(f->data, env, len);
    f->len = len;
    f->next = NULL;
    if (q_tail) q_tail->next = f; else q_head = f;
    q_tail = f;
    sim_tiny_sent++;
    return 0;
}

static int tiny_recv(rupx_transport *t, char *peer, size_t peer_cap, uint8_t *buf, size_t cap) {
    frame *f = q_head;
    int n;
    if ((intptr_t)t->impl != 2 || !f || f->len > cap) return 0;
    q_head = f->next;
    if (!q_head) q_tail = NULL;
    memcpy(buf, f->data, f->len);
    n = (int)f->len;
    free(f);
    if (peer_cap > 1) { peer[0] = '*'; peer[1] = '\0'; }
    return n;
}

static void tiny_close(rupx_transport *t) {
    (void)t;
}

const rupx_transport_ops sim_tiny_ops = {tiny_caps, tiny_open, tiny_send, tiny_recv, tiny_close};
