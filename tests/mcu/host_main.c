/* Host build of the device harness: same checks and vectors, output to stdout. */
#include <stdio.h>

#include "mcu_vectors.h"

static void put(const char *line) {
    puts(line);
}

int main(void) {
    return rupx_mcu_run(put) ? 1 : 0;
}
