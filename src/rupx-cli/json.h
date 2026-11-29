/* Minimal helpers for the node's flat JSON replies (we only read what rupxd writes). */
#ifndef RUPX_CLI_JSON_H
#define RUPX_CLI_JSON_H

#include <stddef.h>
#include <stdint.h>

/* malloc'd copy of the string value of "key" at or after *from (NULL if absent); *from advances. */
char *rupx_json_str(const char *json, const char *key, const char **from);
/* 1 and *out on success for an unsigned integer value. */
int rupx_json_uint(const char *json, const char *key, uint64_t *out);
long rupx_unhex(const char *s, uint8_t *out, size_t cap);
void rupx_tohex(const uint8_t *p, size_t n, char *out);

#endif
