/* SPEC.md §1.4 one-shot helpers over the vendored streaming SHA-256 (sha256_vendor.c). */
#include "rupx/hash.h"

void rupx_sha256(const uint8_t *data, size_t len, uint8_t out[32]) {
    rupx_sha256_ctx h;
    rupx_sha256_init(&h);
    rupx_sha256_write(&h, data, len);
    rupx_sha256_final(&h, out);
}

void rupx_sha256d(const uint8_t *data, size_t len, uint8_t out[32]) {
    uint8_t first[32];
    rupx_sha256(data, len, first);
    rupx_sha256(first, 32, out);
}

void rupx_tagged_hash(const char *tag, const uint8_t *data, size_t len, uint8_t out[32]) {
    rupx_sha256_ctx h;
    rupx_sha256_init_tagged(&h, tag);
    rupx_sha256_write(&h, data, len);
    rupx_sha256_final(&h, out);
}
