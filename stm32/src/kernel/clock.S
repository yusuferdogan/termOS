/*
 * clock.S — sistem saati: 8 MHz HSE -> PLL -> 168 MHz
 *
 * Reset'ten sonra cip 16 MHz'lik ic osilatorle (HSI) calisir. Burada:
 *   1. HSE (kartin 8 MHz saati) acilir, hazir olmasi beklenir
 *   2. Flash bekleme cevrimi 5 yapilir (168 MHz'de flash daha yavas okunur;
 *      bu, saat yukseltilmeden ONCE yapilmalidir)
 *   3. PLL kurulur: 8 / 8 * 336 / 2 = 168 MHz
 *   4. Bolucular: AHB /1 (168), APB1 /4 (42), APB2 /2 (84 MHz)
 *   5. Sistem saati PLL'e cevrilir
 *
 * Voltaj regulatoru olcegi (PWR_CR.VOS) reset degerinde birakilir; F407'de
 * reset degeri "olcek 1"dir ve 168 MHz'e izin verir (RM0090 5.4.1; dogrulanmadi,
 * kartta saatin calismasiyla dolayli olarak sinanir).
 */

#include "stm32f407_regs.inc"

        .syntax unified
        .cpu    cortex-m4
        .thumb

        .equ    CLOCK_TIMEOUT, 0x200000 /* bekleme dongusu ust siniri (HSI'da ~1 sn) */

/*
 * uint32_t clock_init(void)
 *   Girdi   : yok
 *   Cikti   : r0 = cekirdek saati (Hz): 168000000, ya da HSE/PLL baslamadiysa
 *             16000000 (HSI'da kalinir, sistem yavas ama calisir)
 *   Bozar   : r0-r3
 *   Kesme   : acilista, kesmeler kapaliyken bir kez cagrilir
 */
        .section .text.clock_init, "ax", %progbits
        .global clock_init
        .type   clock_init, %function
        .thumb_func
clock_init:
        ldr     r0, =RCC_BASE

        /* 1. HSE'yi ac ve bekle */
        ldr     r1, [r0, #RCC_CR]
        orr     r1, r1, #RCC_CR_HSEON
        str     r1, [r0, #RCC_CR]
        ldr     r2, =CLOCK_TIMEOUT
1:      ldr     r1, [r0, #RCC_CR]
        tst     r1, #RCC_CR_HSERDY
        bne     2f
        subs    r2, r2, #1
        bne     1b
        b       clock_fail

        /* 2. Flash: 5 bekleme cevrimi + on bellekler */
2:      ldr     r3, =FLASH_R_BASE
        ldr     r1, =FLASH_ACR_168M
        str     r1, [r3, #FLASH_ACR]

        /* 3. PLL ayari, sonra PLL'i ac ve kilitlenmesini bekle */
        ldr     r1, =RCC_PLLCFGR_168M
        str     r1, [r0, #RCC_PLLCFGR]
        ldr     r1, [r0, #RCC_CR]
        orr     r1, r1, #RCC_CR_PLLON
        str     r1, [r0, #RCC_CR]
        ldr     r2, =CLOCK_TIMEOUT
3:      ldr     r1, [r0, #RCC_CR]
        tst     r1, #RCC_CR_PLLRDY
        bne     4f
        subs    r2, r2, #1
        bne     3b
        b       clock_fail

        /* 4. Bolucular (once), 5. kaynak secimi (sonra) */
4:      ldr     r1, =RCC_CFGR_PRESC
        str     r1, [r0, #RCC_CFGR]
        orr     r1, r1, #RCC_CFGR_SW_PLL
        str     r1, [r0, #RCC_CFGR]
5:      ldr     r1, [r0, #RCC_CFGR]
        and     r1, r1, #RCC_CFGR_SWS_MASK
        cmp     r1, #RCC_CFGR_SWS_PLL
        bne     5b

        ldr     r0, =SYSCLK_HZ
        bx      lr

clock_fail:
        ldr     r0, =HSI_HZ
        bx      lr
        .size   clock_init, . - clock_init
        .ltorg
