/*
 * led.S — kart ustu dort LED (PD12 yesil, PD13 turuncu, PD14 kirmizi, PD15 mavi)
 *
 * Pinler UM1472 Rev 3 tablo 5'ten: PD12..PD15 satirlarinda LED sutunu
 * GREEN / ORANGE / RED / BLUE. LED'ler aktif yuksek (1 = yanar).
 *
 * Yakma/sondurme BSRR ile yapilir: tek yazma, atomik; kesme icinden de cagrilabilir.
 */

#include "stm32f407_regs.inc"
#include "kernel_layout.h"

        .syntax unified
        .cpu    cortex-m4
        .thumb

        .equ    LED_MASK, 3             /* gecerli LED numaralari 0..3 */

/*
 * void led_init(void)
 *   GPIOD saatini acar, PD12..PD15'i cikis yapar, LED'leri sondurur.
 *   Bozar: r0-r1. Kesme: guvenli degil (acilista bir kez).
 */
        .section .text.led_init, "ax", %progbits
        .global led_init
        .type   led_init, %function
        .thumb_func
led_init:
        ldr     r0, =RCC_BASE
        ldr     r1, [r0, #RCC_AHB1ENR]
        orr     r1, r1, #RCC_AHB1ENR_GPIODEN
        str     r1, [r0, #RCC_AHB1ENR]
        ldr     r1, [r0, #RCC_AHB1ENR]  /* saat acildiktan sonra kisa bekleme */

        ldr     r0, =GPIOD_BASE
        mov     r1, #0xF0000000         /* BSRR ust yari: PD12..PD15 = 0 */
        str     r1, [r0, #GPIO_BSRR]
        ldr     r1, [r0, #GPIO_MODER]
        bic     r1, r1, #0xFF000000     /* PD12..PD15 mod bitleri */
        orr     r1, r1, #0x55000000     /* 01 = cikis */
        str     r1, [r0, #GPIO_MODER]
        bx      lr
        .size   led_init, . - led_init
        .ltorg

/*
 * void led_on(uint32_t led)
 *   Girdi: r0 = LED numarasi (LED_GREEN..LED_BLUE; yalnizca alt 2 bit kullanilir)
 *   Bozar: r0-r2. Kesme: guvenli.
 */
        .section .text.led_on, "ax", %progbits
        .global led_on
        .type   led_on, %function
        .thumb_func
led_on:
        and     r0, r0, #LED_MASK
        adds    r0, r0, #LED_FIRST_PIN
        movs    r1, #1
        lsls    r1, r1, r0              /* BSRR alt yari: set */
        ldr     r2, =GPIOD_BASE
        str     r1, [r2, #GPIO_BSRR]
        bx      lr
        .size   led_on, . - led_on
        .ltorg

/*
 * void led_off(uint32_t led)
 *   Girdi: r0 = LED numarasi. Bozar: r0-r2. Kesme: guvenli.
 */
        .section .text.led_off, "ax", %progbits
        .global led_off
        .type   led_off, %function
        .thumb_func
led_off:
        and     r0, r0, #LED_MASK
        adds    r0, r0, #(LED_FIRST_PIN + 16)
        movs    r1, #1
        lsls    r1, r1, r0              /* BSRR ust yari: reset */
        ldr     r2, =GPIOD_BASE
        str     r1, [r2, #GPIO_BSRR]
        bx      lr
        .size   led_off, . - led_off
        .ltorg

/*
 * void led_toggle(uint32_t led)
 *   Girdi: r0 = LED numarasi. Bozar: r0-r3.
 *   Kesme: okuma ile yazma arasinda ayni LED'i degistiren bir kesme girerse
 *   onun degisikligi ezilir; diger pinler etkilenmez.
 */
        .section .text.led_toggle, "ax", %progbits
        .global led_toggle
        .type   led_toggle, %function
        .thumb_func
led_toggle:
        and     r0, r0, #LED_MASK
        adds    r0, r0, #LED_FIRST_PIN
        movs    r1, #1
        lsls    r1, r1, r0
        ldr     r2, =GPIOD_BASE
        ldr     r3, [r2, #GPIO_ODR]
        tst     r3, r1
        it      ne
        lslne   r1, r1, #16             /* yaniyorsa reset yarisina tasi */
        str     r1, [r2, #GPIO_BSRR]
        bx      lr
        .size   led_toggle, . - led_toggle
        .ltorg

/*
 * uint32_t led_get(uint32_t led)
 *   Girdi: r0 = LED numarasi. Cikti: r0 = 1 yaniyor, 0 sonuk (cikis yazmacindan okunur).
 *   Bozar: r1-r2. Kesme: guvenli.
 */
        .section .text.led_get, "ax", %progbits
        .global led_get
        .type   led_get, %function
        .thumb_func
led_get:
        and     r0, r0, #LED_MASK
        adds    r0, r0, #LED_FIRST_PIN
        ldr     r2, =GPIOD_BASE
        ldr     r1, [r2, #GPIO_ODR]
        lsrs    r1, r1, r0
        and     r0, r1, #1
        bx      lr
        .size   led_get, . - led_get
        .ltorg
