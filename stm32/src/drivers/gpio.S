/*
 * gpio.S — GPIO pin ayari
 *
 * Bir pinin bes ayarini (alternatif fonksiyon, cikis tipi, hiz, cekme direnci,
 * mod) tek cagriyla yapar. Mod EN SON yazilir; boylece pin yeni moda gectigi
 * anda diger ayarlari hazirdir.
 *
 * Portun saati (RCC_AHB1ENR) cagirandan once acilmis olmalidir.
 */

#include "stm32f407_regs.inc"
#include "kernel_layout.h"

        .syntax unified
        .cpu    cortex-m4
        .thumb

/*
 * void gpio_config(uint32_t port_base, uint32_t pin, uint32_t cfg)
 *   Girdi   : r0 = port taban adresi (ornegin GPIOB_BASE)
 *             r1 = pin numarasi (0..15)
 *             r2 = ayar sozcugu, GPIO_CFG_* sabitlerinin VEYA'si:
 *                  [1:0] mod, [2] cikis tipi, [4:3] hiz, [6:5] cekme, [10:7] AF
 *   Cikti   : yok
 *   Bozar   : r3, r12
 *   Kesme   : guvenli DEGIL (register'lar oku-degistir-yaz ile guncellenir);
 *             ayni portu degistiren bir kesme varsa cagiran kesmeleri kapatmali
 */
        .section .text.gpio_config, "ax", %progbits
        .global gpio_config
        .type   gpio_config, %function
        .thumb_func
gpio_config:
        push    {r4, r5, r6, r7}
        lsls    r4, r1, #1              /* r4 = pin * 2 (2 bitlik alanlarin kaymasi) */
        movs    r5, #3
        lsls    r5, r5, r4              /* r5 = 2 bitlik alan maskesi */

        /* --- alternatif fonksiyon: pin 0-7 AFRL, pin 8-15 AFRH; alan 4 bit --- */
        cmp     r1, #8
        ite     lo
        addlo   r12, r0, #GPIO_AFRL
        addhs   r12, r0, #GPIO_AFRH
        and     r6, r1, #7
        lsls    r6, r6, #2              /* r6 = (pin % 8) * 4 */
        ldr     r3, [r12]
        movs    r7, #15
        lsls    r7, r7, r6
        bics    r3, r3, r7
        ubfx    r7, r2, #7, #4
        lsls    r7, r7, r6
        orrs    r3, r3, r7
        str     r3, [r12]

        /* --- cikis tipi: pin basina 1 bit --- */
        ldr     r3, [r0, #GPIO_OTYPER]
        movs    r7, #1
        lsls    r7, r7, r1
        bics    r3, r3, r7
        ubfx    r7, r2, #2, #1
        lsls    r7, r7, r1
        orrs    r3, r3, r7
        str     r3, [r0, #GPIO_OTYPER]

        /* --- hiz --- */
        ldr     r3, [r0, #GPIO_OSPEEDR]
        bics    r3, r3, r5
        ubfx    r7, r2, #3, #2
        lsls    r7, r7, r4
        orrs    r3, r3, r7
        str     r3, [r0, #GPIO_OSPEEDR]

        /* --- cekme direnci --- */
        ldr     r3, [r0, #GPIO_PUPDR]
        bics    r3, r3, r5
        ubfx    r7, r2, #5, #2
        lsls    r7, r7, r4
        orrs    r3, r3, r7
        str     r3, [r0, #GPIO_PUPDR]

        /* --- mod (en son) --- */
        ldr     r3, [r0, #GPIO_MODER]
        bics    r3, r3, r5
        ubfx    r7, r2, #0, #2
        lsls    r7, r7, r4
        orrs    r3, r3, r7
        str     r3, [r0, #GPIO_MODER]

        pop     {r4, r5, r6, r7}
        bx      lr
        .size   gpio_config, . - gpio_config
