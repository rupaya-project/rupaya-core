/* Device builds only. Declared so vendored headers compile; deliberately NOT defined anywhere:
 * any real use of stdio in the device core fails the -nostdlib link. */
#ifndef RUPX_MCU_STDIO_H
#define RUPX_MCU_STDIO_H
typedef struct rupx_mcu_no_file FILE;
extern FILE *stderr;
int printf(const char *fmt, ...);
int fprintf(FILE *f, const char *fmt, ...);
#endif
