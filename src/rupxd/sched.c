/* Capability-aware sending (T095, contracts/transport-plugin.md):
 * - nothing is ever sent on a BCAST_RX (receive-only) transport;
 * - an envelope larger than the transport's max_payload is not sent as is: HEADERS are split into
 *   messages that fit; BLOCK, CMPCT_BLOCK and anything else too large are skipped (the peer gets
 *   headers and transactions, and fetches blocks over a bigger link);
 * - priority on constrained links is HEADERS > TX > CMPCT_BLOCK > BLOCK, which callers get by
 *   sending in that order and by blocks being the first thing dropped. */
#include <stdlib.h>
#include <string.h>

#include "node.h"
#include "rupx/envelope.h"
#include "rupx/error.h"

#define ENV_OVERHEAD (4 + 1 + 4 + 4)

static int send_now(rupx_node *n, rupx_peer *p, uint8_t type, const uint8_t *payload, size_t len) {
    rupx_transport *t = n->transports[p->transport];
    rupx_writer w;
    rupx_writer_init(&w, n->tx, RUPX_MAX_PAYLOAD + ENV_OVERHEAD);
    if (rupx_envelope_encode(&w, n->net, type, payload, len)) return RUPX_ERR_TOO_LONG;
    return t->ops->send(t, p->addr, n->tx, w.len) == 0 ? RUPX_OK : RUPX_ERR_IO;
}

int rupx_sched_send(rupx_node *n, rupx_peer *p, uint8_t type, const uint8_t *payload, size_t len) {
    rupx_transport *t = n->transports[p->transport];
    rupx_transport_caps caps = t->ops->caps(t);
    if (caps.direction == RUPX_DIR_BCAST_RX) return RUPX_ERR_IO;
    if (len + ENV_OVERHEAD <= caps.max_payload) return send_now(n, p, type, payload, len);
    if (type == RUPX_MSG_HEADERS && caps.max_payload > ENV_OVERHEAD + 2 + RUPX_HEADER_LEN) {
        /* Re-chunk: varint count (1 byte for ≤ 127) + whole headers per message. */
        size_t per = (caps.max_payload - ENV_OVERHEAD - 1) / RUPX_HEADER_LEN, off, total;
        rupx_reader r;
        uint64_t count;
        uint8_t *chunk;
        int err = RUPX_OK;
        if (per > 127) per = 127;
        rupx_reader_init(&r, payload, len);
        if (rupx_read_varint(&r, &count) || rupx_reader_remaining(&r) != count * RUPX_HEADER_LEN) return RUPX_ERR_TOO_LONG;
        if (!(chunk = malloc(1 + per * RUPX_HEADER_LEN))) return RUPX_ERR_IO;
        for (off = 0; off < count && !err; off += per) {
            total = count - off < per ? count - off : per;
            chunk[0] = (uint8_t)total;
            memcpy(chunk + 1, payload + r.pos + off * RUPX_HEADER_LEN, total * RUPX_HEADER_LEN);
            err = send_now(n, p, RUPX_MSG_HEADERS, chunk, 1 + total * RUPX_HEADER_LEN);
        }
        free(chunk);
        return err;
    }
    return RUPX_ERR_TOO_LONG; /* too big for this link: skipped by design */
}
