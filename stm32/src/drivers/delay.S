/*
 * delay.S — SysTick ile mesgul beklemeli gecikme (Asama 4)
 *
 * SysTick 1 ms'de bir sifira ulasacak sekilde kurulur, KESME ACILMAZ; delay_ms
 * sayacin "sifira ulasti" bayragini (COUNTFLAG) yoklar. Asama 5'te SysTick
 * cekirdegin tick kesmesi olacak ve bu dosyanin yerini os_sleep alacak.
 */

#include "stm32f407_regs.inc"

        .syntax unified
        .cpu    cortex-m4
        .thumb

        .equ    TICKS_PER_SEC, 1000

/*
 * void delay_init(uint32_t core_hz)
 *   Girdi   : r0 = cekirdek saati (Hz), clock_init'in dondurdugu deger
 *   Cikti   : yok
 *   Bozar   : r0-r2
 *   Kesme   : guvenli degil (acilista bir kez cagrilir)
 */
        .section .text.delay_init, "ax", %progbits
        .global delay_init
        .type   delay_init, %function
        .thumb_func
delay_init:
        mov     r1, #TICKS_PER_SEC
        udiv    r0, r0, r1              /* 1 ms'deki saat cevrimi */
        subs    r0, r0, #1
        ldr     r1, =SYST_CSR
        movs    r2, #0
        str     r2, [r1]                /* once durdur */
        ldr     r2, =SYST_RVR
        str     r0, [r2]
        ldr     r2, =SYST_CVR
        str     r0, [r2]                /* herhangi bir yazma sayaci sifirlar */
        movs    r2, #(SYST_CSR_CLKSOURCE | SYST_CSR_ENABLE)
        str     r2, [r1]
        bx      lr
        .size   delay_init, . - delay_init
        .ltorg

/*
 * void delay_ms(uint32_t ms)
 *   Girdi   : r0 = beklenecek sure (ms); 0 ise hemen doner
 *   Cikti   : yok
 *   Bozar   : r0-r2
 *   Kesme   : guvenli (yalnizca okur); sure en fazla 1 ms eksik olabilir
 */
        .section .text.delay_ms, "ax", %progbits
        .global delay_ms
        .type   delay_ms, %function
        .thumb_func
delay_ms:
        cbz     r0, 2f
        ldr     r1, =SYST_CSR
        ldr     r2, [r1]                /* eski bayragi sil */
1:      ldr     r2, [r1]
        tst     r2, #SYST_CSR_COUNTFLAG
        beq     1b
        subs    r0, r0, #1
        bne     1b
2:      bx      lr
        .size   delay_ms, . - delay_ms
        .ltorg
