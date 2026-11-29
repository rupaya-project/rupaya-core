/* ESP32-S3 (Xtensa LX7, 512 KiB SRAM shared by instruction and data buses): 192 KiB for code
 * (instruction bus 0x40378000) and 192 KiB for data (data bus 0x3FC88000). Build-and-size check. */
ENTRY(_start)
MEMORY { IRAM (rx) : ORIGIN = 0x40378000, LENGTH = 192K
         DRAM (rw) : ORIGIN = 0x3FC88000, LENGTH = 192K }
INCLUDE xtensa_sections.ld
