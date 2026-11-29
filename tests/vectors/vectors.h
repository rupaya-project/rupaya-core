/* Hex test-vector loader (host-side test tooling only).
 *
 * File format, one vector per line:
 *     name | input_hex | expected
 * where expected is lowercase/uppercase hex or "ERR:<code>" for an expected rejection.
 * Blank lines and lines starting with '#' are ignored. Whitespace around fields is trimmed.
 */
#ifndef RUPX_VECTORS_H
#define RUPX_VECTORS_H

#include <stddef.h>
#include <stdint.h>

typedef struct {
    const char *name;
    const uint8_t *input;
    size_t input_len;
    const uint8_t *expected; /* NULL when the vector expects an error */
    size_t expected_len;
    const char *error;       /* "<code>" from "ERR:<code>", or NULL */
    int line;
} rupx_vector;

/* Return 0 to continue, non-zero to stop. */
typedef int (*rupx_vector_cb)(const rupx_vector *v, void *ctx);

/* Returns number of vectors visited, or -1 on I/O error, or -(line) on a malformed line. */
int rupx_vectors_load(const char *path, rupx_vector_cb cb, void *ctx);

/* Decode hex into out (cap bytes). Returns decoded length, or -1 on invalid hex / overflow. */
long rupx_hex_decode(const char *hex, size_t hex_len, uint8_t *out, size_t cap);

#endif
