/* Bridges libsecp256k1's audited internal SHA-256 (vendor/secp256k1/src/hash_impl.h, pinned in
 * vendor/VENDOR.md) to rupx/hash.h. Compiled with vendor flags; contains no hashing logic. */
#include "hash_impl.h"
#include "rupx/hash.h"

typedef char rupx_sha256_state_fits[sizeof(secp256k1_sha256) <= sizeof(rupx_sha256_ctx) ? 1 : -1];

void rupx_sha256_init(rupx_sha256_ctx *h) { secp256k1_sha256_initialize((secp256k1_sha256 *)h); }
void rupx_sha256_init_tagged(rupx_sha256_ctx *h, const char *tag) {
    secp256k1_sha256_initialize_tagged((secp256k1_sha256 *)h, (const unsigned char *)tag, strlen(tag));
}
void rupx_sha256_write(rupx_sha256_ctx *h, const uint8_t *data, size_t len) {
    secp256k1_sha256_write((secp256k1_sha256 *)h, data, len);
}
void rupx_sha256_final(rupx_sha256_ctx *h, uint8_t out[32]) {
    secp256k1_sha256_finalize((secp256k1_sha256 *)h, out);
    secp256k1_sha256_clear((secp256k1_sha256 *)h);
}
