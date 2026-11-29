/* bech32m per BIP350 (polymod checksum, constant 0x2bc830a3), mirroring rupx_ref.bech32m_*. */
#include "rupx/bech32m.h"

#include <string.h>

#include "rupx/error.h"

static const char CHARSET[] = "qpzry9x8gf2tvdw0s3jn54khce6mua7l";
#define BECH32M_CONST 0x2bc830a3u

static uint32_t polymod_step(uint32_t chk, uint8_t v) {
    static const uint32_t gen[5] = {0x3b6a57b2u, 0x26508e6du, 0x1ea119fau, 0x3d4233ddu, 0x2a1462b3u};
    uint32_t b = chk >> 25;
    int i;
    chk = (chk & 0x1ffffffu) << 5 ^ v;
    for (i = 0; i < 5; i++)
        if ((b >> i) & 1) chk ^= gen[i];
    return chk;
}

static uint32_t hrp_polymod(const char *hrp, size_t n) {
    uint32_t chk = 1;
    size_t i;
    for (i = 0; i < n; i++) chk = polymod_step(chk, (uint8_t)((unsigned char)hrp[i] >> 5));
    chk = polymod_step(chk, 0);
    for (i = 0; i < n; i++) chk = polymod_step(chk, (uint8_t)((unsigned char)hrp[i] & 31));
    return chk;
}

int rupx_bech32m_encode(const char *hrp, const uint8_t *data, size_t len, char *out, size_t cap) {
    size_t hl = strlen(hrp), pos = 0, i;
    uint32_t acc = 0, chk;
    int bits = 0;
    uint8_t d5[RUPX_BECH32M_MAX_LEN];
    size_t n5 = 0;
    for (i = 0; i < len; i++) { /* 8 -> 5 bits, padded */
        acc = (acc << 8) | data[i];
        bits += 8;
        while (bits >= 5) {
            bits -= 5;
            if (n5 == sizeof d5) return RUPX_ERR_BUFFER_FULL;
            d5[n5++] = (uint8_t)((acc >> bits) & 31);
        }
    }
    if (bits) d5[n5++] = (uint8_t)((acc << (5 - bits)) & 31);
    if (hl + 1 + n5 + 6 + 1 > cap || hl + 1 + n5 + 6 > RUPX_BECH32M_MAX_LEN) return RUPX_ERR_BUFFER_FULL;
    chk = hrp_polymod(hrp, hl);
    for (i = 0; i < n5; i++) chk = polymod_step(chk, d5[i]);
    for (i = 0; i < 6; i++) chk = polymod_step(chk, 0);
    chk ^= BECH32M_CONST;
    memcpy(out, hrp, hl);
    pos = hl;
    out[pos++] = '1';
    for (i = 0; i < n5; i++) out[pos++] = CHARSET[d5[i]];
    for (i = 0; i < 6; i++) out[pos++] = CHARSET[(chk >> (5 * (5 - i))) & 31];
    out[pos] = '\0';
    return RUPX_OK;
}

/* Shared parser: validates characters, case, separator and checksum; returns 5-bit data. */
static int parse(const char *s, size_t len, size_t max_len, size_t *sep, uint8_t *d5, size_t *n5) {
    size_t i;
    int lower = 0, upper = 0;
    uint32_t chk;
    char hrp[RUPX_BECH32M_MAX_LEN];
    if (len > max_len || len < 8) return RUPX_ERR_BAD_ADDRESS;
    for (i = 0; i < len; i++) {
        unsigned char c = (unsigned char)s[i];
        if (c < 33 || c > 126) return RUPX_ERR_BAD_ADDRESS;
        lower |= c >= 'a' && c <= 'z';
        upper |= c >= 'A' && c <= 'Z';
    }
    if (lower && upper) return RUPX_ERR_BAD_ADDRESS;
    for (*sep = len; *sep > 0 && s[*sep - 1] != '1'; (*sep)--) {}
    if (*sep == 0) return RUPX_ERR_BAD_ADDRESS;
    (*sep)--; /* index of the separator */
    if (*sep < 1 || *sep + 7 > len) return RUPX_ERR_BAD_ADDRESS;
    for (i = 0; i < *sep; i++) hrp[i] = (char)(s[i] >= 'A' && s[i] <= 'Z' ? s[i] + 32 : s[i]);
    chk = hrp_polymod(hrp, *sep);
    *n5 = 0;
    for (i = *sep + 1; i < len; i++) {
        char c = (char)(s[i] >= 'A' && s[i] <= 'Z' ? s[i] + 32 : s[i]);
        const char *p = strchr(CHARSET, c);
        if (!p || !c) return RUPX_ERR_BAD_ADDRESS;
        chk = polymod_step(chk, (uint8_t)(p - CHARSET));
        d5[(*n5)++] = (uint8_t)(p - CHARSET);
    }
    if (chk != BECH32M_CONST) return RUPX_ERR_BAD_ADDRESS;
    *n5 -= 6;
    return RUPX_OK;
}

int rupx_bech32m_verify(const char *s, size_t len, size_t max_len) {
    uint8_t d5[RUPX_BECH32M_MAX_LEN];
    size_t sep, n5;
    return parse(s, len, max_len, &sep, d5, &n5);
}

int rupx_bech32m_decode(const char *s, size_t max_len, char *hrp_out, size_t hrp_cap, uint8_t *data,
                        size_t cap, size_t *len) {
    uint8_t d5[RUPX_BECH32M_MAX_LEN];
    size_t sep, n5, i, n = 0;
    uint32_t acc = 0;
    int bits = 0, err;
    if ((err = parse(s, strlen(s), max_len, &sep, d5, &n5))) return err;
    if (sep + 1 > hrp_cap) return RUPX_ERR_BAD_ADDRESS;
    for (i = 0; i < sep; i++) hrp_out[i] = (char)(s[i] >= 'A' && s[i] <= 'Z' ? s[i] + 32 : s[i]);
    hrp_out[sep] = '\0';
    for (i = 0; i < n5; i++) { /* 5 -> 8 bits, no padding allowed */
        acc = (acc << 5) | d5[i];
        bits += 5;
        if (bits >= 8) {
            bits -= 8;
            if (n == cap) return RUPX_ERR_BAD_ADDRESS;
            data[n++] = (uint8_t)((acc >> bits) & 0xff);
        }
    }
    if (bits >= 5 || ((acc << (8 - bits)) & 0xff)) return RUPX_ERR_BAD_ADDRESS;
    *len = n;
    return RUPX_OK;
}
