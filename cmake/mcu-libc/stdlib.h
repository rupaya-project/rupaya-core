/* Device builds only. Declared so vendored headers compile; deliberately NOT defined anywhere:
 * if the device core ever calls one of these, the -nostdlib link fails. */
#ifndef RUPX_MCU_STDLIB_H
#define RUPX_MCU_STDLIB_H
#include <stddef.h>
void *malloc(size_t n);
void free(void *p);
void abort(void);
#endif
