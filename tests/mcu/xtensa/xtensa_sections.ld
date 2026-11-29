SECTIONS {
  .vectors : { KEEP(*(.vectors)) } > IRAM
  .text : { *(.text.start) *(.literal .text .literal.* .text.*) } > IRAM
  .rodata : { *(.rodata*) } > DRAM
  .data : { *(.data*) } > DRAM
  .bss (NOLOAD) : { _sbss = .; *(.bss*) *(COMMON) . = ALIGN(4); _ebss = .; } > DRAM
  _estack = ORIGIN(DRAM) + LENGTH(DRAM);
  /DISCARD/ : { *(.comment) *(.xtensa.info) *(.xt.*) }
}
