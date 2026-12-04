/* RP2040 (Raspberry Pi Pico): the image runs from its 264 KiB SRAM, loaded by a debug probe
 * (SWD, e.g. openocd + semihosting) so no flash boot stage is needed. */
MEMORY { FLASH (rx) : ORIGIN = 0x20000000, LENGTH = 200K
         RAM (rwx)  : ORIGIN = 0x20032000, LENGTH = 64K
         XIP (rx)   : ORIGIN = 0x10000000, LENGTH = 2M }
/* The embedded test vectors (about 100 KB with the SLH-DSA signatures) do not fit beside the code
 * in SRAM: they go to the Pico's QSPI flash, which the probe programs along with the image. */
SECTIONS { .vectors : { *vectors_embedded.c.obj(.rodata*) } > XIP }
INCLUDE sections.ld
