/* bech32m (BIP350) without the 90-character segwit limit (SPEC.md §9.1). Host only. */
#ifndef RUPX_BECH32M_H
#define RUPX_BECH32M_H

#include <stddef.h>
#include <stdint.h>

#define RUPX_BECH32M_MAX_LEN 1023

/* Encode 8-bit data under hrp. Returns RUPX_OK or RUPX_ERR_BUFFER_FULL. */
int rupx_bech32m_encode(const char *hrp, const uint8_t *data, size_t len, char *out, size_t cap);
/* Decode into hrp_out (lowercase) and 8-bit data. RUPX_ERR_BAD_ADDRESS on any defect. */
int rupx_bech32m_decode(const char *s, size_t max_len, char *hrp_out, size_t hrp_cap, uint8_t *data,
                        size_t cap, size_t *len);
/* Checksum/format check only (5-bit data need not convert to bytes); for the BIP350 vectors. */
int rupx_bech32m_verify(const char *s, size_t len, size_t max_len);

#endif
