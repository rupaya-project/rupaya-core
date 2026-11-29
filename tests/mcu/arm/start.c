/* Cortex-M reset and ARM semihosting (BKPT 0xAB). Works on v6-M (Cortex-M0+, RP2040) and v7E-M
 * (Cortex-M4, STM32F4). */
#include <stdint.h>

extern uint32_t _sidata, _sdata, _edata, _sbss, _ebss, _estack;
int main(void);

static int semihost(int op, const void *arg) {
    register int r0 __asm__("r0") = op;
    register const void *r1 __asm__("r1") = arg;
    __asm__ volatile("bkpt 0xAB" : "+r"(r0) : "r"(r1) : "memory");
    return r0;
}

void rupx_mcu_puts(const char *line) {
    semihost(0x04, line); /* SYS_WRITE0 */
    semihost(0x04, "\n");
}

void rupx_mcu_halt(int code) {
    /* SYS_EXIT: ADP_Stopped_ApplicationExit = success, RunTimeErrorUnknown = failure */
    semihost(0x18, (const void *)(uintptr_t)(code == 0 ? 0x20026 : 0x20023));
    for (;;) {
    }
}

void Reset_Handler(void) {
    uint32_t *s = &_sidata, *d = &_sdata;
    while (d < &_edata) *d++ = *s++;
    for (d = &_sbss; d < &_ebss; d++) *d = 0;
    main();
    rupx_mcu_halt(1);
}

static void Fault_Handler(void) {
    rupx_mcu_puts("FAULT");
    rupx_mcu_halt(4);
}

/* Initial stack pointer, reset, NMI, HardFault (and the rest of the M4 system vectors). */
__attribute__((section(".isr_vector"), used)) const uintptr_t vectors[16] = {
    (uintptr_t)&_estack, (uintptr_t)Reset_Handler, (uintptr_t)Fault_Handler, (uintptr_t)Fault_Handler,
    (uintptr_t)Fault_Handler, (uintptr_t)Fault_Handler, (uintptr_t)Fault_Handler,
};
