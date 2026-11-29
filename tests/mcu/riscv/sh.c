#include <stdint.h>

int rupx_semihost(int op, const void *arg);

void rupx_mcu_puts(const char *line) {
    rupx_semihost(0x04, line); /* SYS_WRITE0 */
    rupx_semihost(0x04, "\n");
}

void rupx_mcu_halt(int code) {
    rupx_semihost(0x18, (const void *)(uintptr_t)(code == 0 ? 0x20026 : 0x20023)); /* SYS_EXIT */
    for (;;) {
    }
}
