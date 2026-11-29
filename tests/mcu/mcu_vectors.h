/* Test vectors compiled into the firmware image, and the checks that run them (T106). */
#ifndef RUPX_MCU_VECTORS_H
#define RUPX_MCU_VECTORS_H

#include <stddef.h>
#include <stdint.h>

typedef struct {
    const char *name;
    const uint8_t *input;
    uint32_t input_len;
    const uint8_t *expected; /* NULL when an error is expected */
    uint32_t expected_len;
    const char *error;       /* "<code>" or NULL */
} rupx_mcu_vector;

typedef struct {
    const char *name;        /* file name without ".hex" */
    const rupx_mcu_vector *v;
    unsigned n;
} rupx_mcu_suite;

extern const rupx_mcu_suite rupx_mcu_suites[];
extern const unsigned rupx_mcu_n_suites;

/* Run every suite, reporting through puts_fn (one line per call, no newline). Ends with
 * "ALL VECTORS PASS" or "FAILED: <n>". Returns the number of failures. */
unsigned rupx_mcu_run(void (*puts_fn)(const char *line));

#endif
