/* Transport plugin interface, exactly per specs/001-rupx-protocol-v1/contracts/transport-plugin.md.
 * A transport moves opaque envelopes; it never interprets payloads or makes consensus decisions. */
#ifndef RUPX_TRANSPORT_H
#define RUPX_TRANSPORT_H

#include <stddef.h>
#include <stdint.h>

/* Longest peer address a transport may report, NUL included (v3 onion + port is 67 chars). */
#define RUPX_ADDR_MAX 100

typedef enum { RUPX_BW_HIGH, RUPX_BW_LOW, RUPX_BW_TINY } rupx_bandwidth;
typedef enum { RUPX_DIR_DUPLEX, RUPX_DIR_BCAST_TX, RUPX_DIR_BCAST_RX } rupx_direction;
typedef enum { RUPX_LAT_LIVE, RUPX_LAT_STORE_FORWARD } rupx_latency;

typedef struct {
    const char *name;          /* "tcp", "tor", "i2p", "pt-obfs4", "qr", "sms", "file", "lan", "bt" */
    rupx_bandwidth bandwidth;
    rupx_direction direction;
    rupx_latency latency;
    uint32_t max_payload;      /* bytes per envelope */
} rupx_transport_caps;

typedef struct rupx_transport rupx_transport;

typedef struct {
    rupx_transport_caps (*caps)(const rupx_transport *t);
    int (*open)(rupx_transport *t, const char *config);     /* 0 = ok, <0 = error code */
    int (*send)(rupx_transport *t, const char *peer, const uint8_t *env, size_t len);
    /* Non-blocking: returns bytes written to buf, 0 if none, <0 on error. */
    int (*recv)(rupx_transport *t, char *peer_out, size_t peer_cap, uint8_t *buf, size_t cap);
    void (*close)(rupx_transport *t);
} rupx_transport_ops;

/* A transport instance: its operations plus plugin-private state. */
struct rupx_transport {
    const rupx_transport_ops *ops;
    void *impl;
    /* Envelopes dropped because they failed §6.1 checks; counted against peers. */
    uint64_t dropped_bad_envelopes;
};

#endif
