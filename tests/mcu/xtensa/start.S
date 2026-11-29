/* Xtensa reset and QEMU simcall semihosting. Two ABIs: call0 (ESP8266 / LX106, run in QEMU's
 * "sim" machine) and windowed (ESP32 / LX6, ESP32-S3 / LX7). */
#ifndef __XTENSA_CALL0_ABI__
/* Window overflow/underflow handlers at VECBASE (standard Xtensa layout, as in Espressif's
 * window_vectors.S): spill and refill register windows on deep call chains. */
    .section .vectors, "ax"
    .align 1024
    .globl _vecbase
_vecbase:
    .org 0x00
_WindowOverflow4:
    s32e a0, a5, -16
    s32e a1, a5, -12
    s32e a2, a5, -8
    s32e a3, a5, -4
    rfwo
    .org 0x40
_WindowUnderflow4:
    l32e a0, a5, -16
    l32e a1, a5, -12
    l32e a2, a5, -8
    l32e a3, a5, -4
    rfwu
    .org 0x80
_WindowOverflow8:
    s32e a0, a9, -16
    l32e a0, a1, -12
    s32e a1, a9, -12
    s32e a2, a9, -8
    s32e a3, a9, -4
    s32e a4, a0, -32
    s32e a5, a0, -28
    s32e a6, a0, -24
    s32e a7, a0, -20
    rfwo
    .org 0xC0
_WindowUnderflow8:
    l32e a1, a9, -12
    l32e a0, a9, -16
    l32e a7, a1, -12
    l32e a2, a9, -8
    l32e a4, a7, -32
    l32e a3, a9, -4
    l32e a5, a7, -28
    l32e a6, a7, -24
    l32e a7, a7, -20
    rfwu
    .org 0x100
_WindowOverflow12:
    s32e a0, a13, -16
    l32e a0, a1, -12
    s32e a1, a13, -12
    s32e a2, a13, -8
    s32e a3, a13, -4
    s32e a4, a0, -48
    s32e a5, a0, -44
    s32e a6, a0, -40
    s32e a7, a0, -36
    s32e a8, a0, -32
    s32e a9, a0, -28
    s32e a10, a0, -24
    s32e a11, a0, -20
    rfwo
    .org 0x140
_WindowUnderflow12:
    l32e a1, a13, -12
    l32e a0, a13, -16
    l32e a11, a1, -12
    l32e a2, a13, -8
    l32e a4, a11, -48
    l32e a8, a11, -32
    l32e a3, a13, -4
    l32e a5, a11, -44
    l32e a6, a11, -40
    l32e a7, a11, -36
    l32e a9, a11, -28
    l32e a10, a11, -24
    l32e a11, a11, -20
    rfwu
#endif

    .section .text.start, "ax"
    .literal_position
    .align 4
    .globl _start
_start:
#ifdef __XTENSA_CALL0_ABI__
    movi a1, _estack
#else
    movi a0, 0                  /* one register window, starting at 0 */
    wsr a0, windowbase
    rsync
    movi a0, 1
    wsr a0, windowstart
    rsync
    movi a0, _vecbase
    wsr a0, vecbase
    rsync
    movi a1, _estack - 16       /* the outermost frame's save area must be real memory */
    movi a0, 0x4002F            /* PS: WOE (window overflow exceptions) | UM | INTLEVEL 15 */
    wsr a0, ps
    rsync
#endif
    movi a2, _sbss
    movi a3, _ebss
    movi a4, 0
1:  bgeu a2, a3, 2f
    s32i a4, a2, 0
    addi a2, a2, 4
    j 1b
2:
#ifdef __XTENSA_CALL0_ABI__
    call0 main
    movi a2, 1
    call0 rupx_mcu_halt
#else
    call4 main
    movi a6, 1
    call4 rupx_mcu_halt
#endif
3:  j 3b

/* int rupx_simcall(int nr, int a, int b, int c): QEMU's Xtensa semihosting (a2 = call, a3.. args). */
    .literal_position
    .align 4
    .globl rupx_simcall
    .type rupx_simcall, @function
rupx_simcall:
#ifdef __XTENSA_CALL0_ABI__
    simcall
    ret
#else
    entry a1, 32
    simcall
    retw
#endif
