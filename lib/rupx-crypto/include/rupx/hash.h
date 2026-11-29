/* SPEC.md §1.4: SHA-256, SHA-256d and BIP340-style tagged hashes.
 * Thin wrapper over libsecp256k1's audited SHA-256 (vendor/secp256k1, pinned); no heap. */
#ifndef RUPX_HASH_H
#define RUPX_HASH_H

#include <stddef.h>
#include <stdint.h>

/* Opaque streaming state; large enough for the vendored implementation (checked at build time). */
typedef struct {
    uint64_t opaque[16];
} rupx_sha256_ctx;

void rupx_sha256_init(rupx_sha256_ctx *h);
/* Initialises h as H_tag: SHA256(SHA256(tag) || SHA256(tag) || ...). tag is ASCII, NUL-terminated. */
void rupx_sha256_init_tagged(rupx_sha256_ctx *h, const char *tag);
void rupx_sha256_write(rupx_sha256_ctx *h, const uint8_t *data, size_t len);
void rupx_sha256_final(rupx_sha256_ctx *h, uint8_t out[32]);

void rupx_sha256(const uint8_t *data, size_t len, uint8_t out[32]);
void rupx_sha256d(const uint8_t *data, size_t len, uint8_t out[32]);
void rupx_tagged_hash(const char *tag, const uint8_t *data, size_t len, uint8_t out[32]);

#endif
