/* ESP32 (Xtensa LX6, 520 KiB SRAM): 128 KiB instruction RAM at 0x40080000, data RAM from
 * 0x3FFB0000. Build-and-size check; flashing a real board also needs esptool's image header. */
ENTRY(_start)
MEMORY { IRAM (rx) : ORIGIN = 0x40080000, LENGTH = 128K
         DRAM (rw) : ORIGIN = 0x3FFB0000, LENGTH = 320K } /* SRAM2 + SRAM1 data view, to 0x40000000 */
INCLUDE xtensa_sections.ld
