/* SPEC.md §6: the one envelope every transport carries. */
#ifndef RUPX_ENVELOPE_H
#define RUPX_ENVELOPE_H

#include <stddef.h>
#include <stdint.h>

#include "rupx/encoding.h"

#define RUPX_MAX_PAYLOAD (2u * 1024u * 1024u)
#define RUPX_ENVELOPE_OVERHEAD (4 + 1 + 4 + 4) /* magic, type, max 4-byte length for 2 MiB, checksum */

typedef enum { RUPX_NET_MAINNET = 0, RUPX_NET_TESTNET = 1, RUPX_NET_REGTEST = 2 } rupx_net;

enum {
    RUPX_MSG_VERSION = 0x01, RUPX_MSG_PING = 0x02, RUPX_MSG_PONG = 0x03, RUPX_MSG_INV = 0x04,
    RUPX_MSG_GETDATA = 0x05, RUPX_MSG_GETHEADERS = 0x06, RUPX_MSG_HEADERS = 0x07, RUPX_MSG_TX = 0x08,
    RUPX_MSG_BLOCK = 0x09, RUPX_MSG_CMPCT_BLOCK = 0x0a, RUPX_MSG_PEERS = 0x0b,
    RUPX_MSG_GETPROOF = 0x0c, RUPX_MSG_PROOF = 0x0d
};

const uint8_t *rupx_net_magic(rupx_net net);  /* 4 bytes */
uint16_t rupx_net_default_port(rupx_net net);

/* Decode one envelope from the start of buf. On RUPX_OK sets type, payload (pointing into buf)
 * and *consumed. RUPX_ERR_TRUNCATED means "need more bytes"; any other error means the stream
 * is corrupt and the peer should be dropped. */
int rupx_envelope_decode(rupx_net net, const uint8_t *buf, size_t len, uint8_t *type,
                         const uint8_t **payload, size_t *payload_len, size_t *consumed);

/* Append an envelope to w. */
int rupx_envelope_encode(rupx_writer *w, rupx_net net, uint8_t type, const uint8_t *payload,
                         size_t payload_len);

#endif
