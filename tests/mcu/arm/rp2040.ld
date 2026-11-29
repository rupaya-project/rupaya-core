/* RP2040 (Raspberry Pi Pico): the image runs from its 264 KiB SRAM, loaded by a debug probe
 * (SWD, e.g. openocd + semihosting) so no flash boot stage is needed. */
MEMORY { FLASH (rx) : ORIGIN = 0x20000000, LENGTH = 200K
         RAM (rwx)  : ORIGIN = 0x20032000, LENGTH = 64K }
INCLUDE sections.ld
