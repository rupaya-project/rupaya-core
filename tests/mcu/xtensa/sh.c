#include <stdint.h>
#include <string.h>

int rupx_simcall(int nr, int a, int b, int c);

static void write_str(const char *s) {
    rupx_simcall(4, 1, (int)(uintptr_t)s, (int)strlen(s)); /* SYS_write(stdout, buf, len) */
}

void rupx_mcu_puts(const char *line) {
    write_str(line);
    write_str("\n");
}

void rupx_mcu_halt(int code) {
    rupx_simcall(1, code, 0, 0); /* SYS_exit(code) */
    for (;;) {
    }
}
