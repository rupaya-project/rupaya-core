/* STM32F405 (QEMU netduinoplus2): 1 MiB flash, 128 KiB SRAM. Code and vectors in flash; .data
 * copied to RAM by Reset_Handler. */
MEMORY { FLASH (rx) : ORIGIN = 0x08000000, LENGTH = 1024K
         RAM (rwx)  : ORIGIN = 0x20000000, LENGTH = 128K }
INCLUDE sections.ld
