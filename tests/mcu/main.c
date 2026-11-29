/* Bare-metal entry for every target: run the vectors, report over semihosting, exit with the
 * result (QEMU passes it on as its own exit status). */
#include "mcu_vectors.h"

void rupx_mcu_puts(const char *line); /* per architecture: semihosting write */
void rupx_mcu_halt(int code);          /* per architecture: semihosting exit; never returns */

int main(void) {
    rupx_mcu_puts("rupx device core: running published vectors");
    rupx_mcu_halt(rupx_mcu_run(rupx_mcu_puts) ? 1 : 0);
    return 0;
}
