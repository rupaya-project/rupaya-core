/* RV32 reset: stack, zero .bss, main. RISC-V semihosting is the ARM call set behind the
 * slli/ebreak/srai sequence (uncompressed, so the debugger/QEMU can recognise it). */
    .section .text.start
    .globl _start
_start:
    la sp, _estack
    la t0, _sbss
    la t1, _ebss
1:  bgeu t0, t1, 2f
    sw zero, 0(t0)
    addi t0, t0, 4
    j 1b
2:  call main
    li a0, 1
    call rupx_mcu_halt

    .globl rupx_semihost
    .balign 16
    .option push
    .option norvc
rupx_semihost:              /* a0 = op, a1 = argument; returns a0 */
    slli zero, zero, 0x1f
    ebreak
    srai zero, zero, 7
    ret
    .option pop
