# Contract: Transport Plugin Interface (v1)

A transport moves opaque envelopes. It never parses payloads and never makes consensus decisions.

```c
typedef enum { RUPX_BW_HIGH, RUPX_BW_LOW, RUPX_BW_TINY } rupx_bandwidth;
typedef enum { RUPX_DIR_DUPLEX, RUPX_DIR_BCAST_TX, RUPX_DIR_BCAST_RX } rupx_direction;
typedef enum { RUPX_LAT_LIVE, RUPX_LAT_STORE_FORWARD } rupx_latency;

typedef struct {
    const char     *name;          /* "tcp", "tor", "i2p", "pt-obfs4", "qr", "sms", "file", "lan", "bt" */
    rupx_bandwidth  bandwidth;
    rupx_direction  direction;
    rupx_latency    latency;
    uint32_t        max_payload;   /* bytes per envelope */
} rupx_transport_caps;

typedef struct rupx_transport rupx_transport;

typedef struct {
    rupx_transport_caps (*caps)(const rupx_transport *t);
    int  (*open)(rupx_transport *t, const char *config);      /* 0 = ok, <0 = error code */
    int  (*send)(rupx_transport *t, const char *peer, const uint8_t *env, size_t len);
    /* Non-blocking: returns bytes written to buf, 0 if none, <0 on error. */
    int  (*recv)(rupx_transport *t, char *peer_out, size_t peer_cap, uint8_t *buf, size_t cap);
    void (*close)(rupx_transport *t);
} rupx_transport_ops;
```

## Rules

- Envelopes larger than `max_payload` are not sent on that transport; the node sends smaller
  messages (headers, single txs) instead.
- Priority on constrained transports: `HEADERS` > `TX` > `CMPCT_BLOCK` > `BLOCK`.
- `BCAST_RX` transports (e.g. future satellite receive) never call `send`.
- `STORE_FORWARD` transports (file, SMS, QR) may deliver hours or days late; the node treats all
  received data identically regardless of age.
- A plugin MUST tolerate garbage input: invalid envelopes (bad magic/checksum/length) are dropped
  and counted against the peer.
- Adding a new plugin (LoRa, HF, satellite) requires no change to `rupx-core` or `rupx-vm`.
