/* The only C library the device image gets (T108): the five string functions the core and
 * libsecp256k1 call, and libsecp256k1's two default callbacks. No malloc, no stdio. Linked with
 * -nostdlib, so any other libc call in the core fails the build: that is the freestanding proof. */
#include <stddef.h>
#include <stdint.h>

void *memcpy(void *dst, const void *src, size_t n) {
    uint8_t *d = dst;
    const uint8_t *s = src;
    while (n--) *d++ = *s++;
    return dst;
}

void *memmove(void *dst, const void *src, size_t n) {
    uint8_t *d = dst;
    const uint8_t *s = src;
    if (d < s) {
        while (n--) *d++ = *s++;
    } else {
        while (n--) d[n] = s[n];
    }
    return dst;
}

void *memset(void *dst, int c, size_t n) {
    uint8_t *d = dst;
    while (n--) *d++ = (uint8_t)c;
    return dst;
}

int memcmp(const void *a, const void *b, size_t n) {
    const uint8_t *x = a, *y = b;
    for (; n; n--, x++, y++)
        if (*x != *y) return *x < *y ? -1 : 1;
    return 0;
}

size_t strlen(const char *s) {
    const char *p = s;
    while (*p) p++;
    return (size_t)(p - s);
}

int strcmp(const char *a, const char *b) {
    while (*a && *a == *b) a++, b++;
    return (unsigned char)*a - (unsigned char)*b;
}

int strncmp(const char *a, const char *b, size_t n) {
    for (; n; n--, a++, b++)
        if (*a != *b || !*a) return (unsigned char)*a - (unsigned char)*b;
    return 0;
}

char *strchr(const char *s, int c) {
    for (;; s++) {
        if (*s == (char)c) return (char *)s;
        if (!*s) return NULL;
    }
}

/* libsecp256k1 (USE_EXTERNAL_DEFAULT_CALLBACKS): misuse is a bug, so stop. */
extern void rupx_mcu_halt(int code);
void secp256k1_default_illegal_callback_fn(const char *str, void *data) {
    (void)str;
    (void)data;
    rupx_mcu_halt(2);
}
void secp256k1_default_error_callback_fn(const char *str, void *data) {
    (void)str;
    (void)data;
    rupx_mcu_halt(3);
}
