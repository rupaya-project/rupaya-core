/* SPEC.md §6: envelope encode/decode, in the order rupx_ref.env_decode checks. */
#include "rupx/envelope.h"

#include <string.h>

#include "rupx/error.h"
#include "rupx/hash.h"

static const uint8_t magics[3][4] = {{'R', 'U', 'P', 'X'}, {'r', 'u', 'p', 't'}, {'r', 'u', 'p', 'r'}};
static const uint16_t ports[3] = {7865, 17865, 27865};

const uint8_t *rupx_net_magic(rupx_net net) {
    return magics[net];
}

uint16_t rupx_net_default_port(rupx_net net) {
    return ports[net];
}

int rupx_envelope_decode(rupx_net net, const uint8_t *buf, size_t len, uint8_t *type,
                         const uint8_t **payload, size_t *payload_len, size_t *consumed) {
    rupx_reader r;
    uint64_t n;
    uint8_t sum[32];
    int err;
    if (len < 4) return RUPX_ERR_TRUNCATED;
    if (memcmp(buf, magics[net], 4) != 0) return RUPX_ERR_BAD_MAGIC;
    if (len < 5) return RUPX_ERR_TRUNCATED;
    rupx_reader_init(&r, buf, len);
    r.pos = 5;
    if ((err = rupx_read_varint(&r, &n))) return err; /* TRUNCATED, NONMINIMAL or OVERFLOW */
    if (n > RUPX_MAX_PAYLOAD) return RUPX_ERR_TOO_LONG;
    if (rupx_reader_remaining(&r) < n + 4) return RUPX_ERR_TRUNCATED;
    rupx_sha256(buf + r.pos, (size_t)n, sum);
    if (memcmp(buf + r.pos + n, sum, 4) != 0) return RUPX_ERR_BAD_CHECKSUM;
    *type = buf[4];
    *payload = buf + r.pos;
    *payload_len = (size_t)n;
    *consumed = r.pos + (size_t)n + 4;
    return RUPX_OK;
}

int rupx_envelope_encode(rupx_writer *w, rupx_net net, uint8_t type, const uint8_t *payload,
                         size_t payload_len) {
    uint8_t sum[32];
    if (payload_len > RUPX_MAX_PAYLOAD) return RUPX_ERR_TOO_LONG;
    rupx_sha256(payload, payload_len, sum);
    rupx_write_raw(w, magics[net], 4);
    rupx_write_u8(w, type);
    rupx_write_bytes(w, payload, payload_len);
    return rupx_write_raw(w, sum, 4);
}
