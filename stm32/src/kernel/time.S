/*
 * time.S — os_sleep, os_yield, os_uptime_ms
 *
 * Bu asamada gorevler ayricalikli calisir ve bu fonksiyonlari dogrudan
 * cagirir; Asama 7'de SVC sistem cagrilarinin arkasina alinacaklar.
 */

#include "stm32f407_regs.inc"
#include "kernel_layout.h"

        .syntax unified
        .cpu    cortex-m4
        .thumb

/*
 * void os_sleep(uint32_t ms)
 *   Gorevi ms tick boyunca uyutur; bu surede islemci baska gorevlere kalir.
 *   Tick sinirina gore sayildigi icin gercek sure (ms - 1, ms] araligindadir.
 *   ms = 0 ise os_yield gibi davranir.
 *   Girdi   : r0 = sure (ms)
 *   Bozar   : r0-r2
 *   Kesme   : yalnizca gorevden cagrilir (kesme icinden ya da kesmeler
 *             kapaliyken cagrilmaz)
 */
        .section .text.os_sleep, "ax", %progbits
        .global os_sleep
        .type   os_sleep, %function
        .thumb_func
os_sleep:
        cbz     r0, os_yield_body
        cpsid   i
        ldr     r1, =k_current
        ldr     r1, [r1]
        str     r0, [r1, #TCB_WAKE]
        movs    r2, #TASK_SLEEPING
        strb    r2, [r1, #TCB_STATE]
        ldr     r1, =SCB_ICSR
        mov     r2, #SCB_ICSR_PENDSVSET
        str     r2, [r1]
        cpsie   i
        isb                             /* PendSV burada girer; gorev uyaninca devam eder */
        bx      lr

/*
 * void os_yield(void)
 *   Islemciyi gonullu birakir: ayni ya da daha yuksek oncelikli hazir gorev
 *   varsa ona gecilir, yoksa hemen geri donulur.
 *   Bozar   : r0-r1
 *   Kesme   : yalnizca gorevden cagrilir
 */
        .global os_yield
        .type   os_yield, %function
        .thumb_func
os_yield:
os_yield_body:
        ldr     r0, =k_current
        ldr     r0, [r0]
        movs    r1, #0
        strb    r1, [r0, #TCB_SLICE]    /* kalan dilimden vazgec: sira baskasina gecsin */
        ldr     r0, =SCB_ICSR
        mov     r1, #SCB_ICSR_PENDSVSET
        str     r1, [r0]
        isb
        bx      lr
        .size   os_yield, . - os_yield
        .size   os_sleep, . - os_sleep
        .ltorg

/*
 * uint32_t os_uptime_ms(void)
 *   Cikti: r0 = os_start'tan beri gecen sure (ms; ~49 gunde basa doner)
 *   Bozar: yok. Kesme: guvenli (tek sozcuk okuma).
 */
        .section .text.os_uptime_ms, "ax", %progbits
        .global os_uptime_ms
        .type   os_uptime_ms, %function
        .thumb_func
os_uptime_ms:
        ldr     r0, =k_ticks
        ldr     r0, [r0]
        bx      lr
        .size   os_uptime_ms, . - os_uptime_ms
        .ltorg
