/*
 * spi2.S — SPI2 master surucusu (FPGA "GPU" baglantisi)
 *
 * Pinler (GPIOB):  PB12 NSS (GPIO cikis, yazilimla surulur)
 *                  PB13 SCK, PB14 MISO, PB15 MOSI (alternatif fonksiyon 5)
 *                  PB11 KEY_IRQ (giris; Asama 6'da EXTI olacak, simdilik yalnizca ayarlanir)
 * Pin kontrolu: UM1472 Rev 3 tablo 5'te PB11..PB15 satirlarinin kart bileseni
 * sutunlari bos (komsu PB10 mikrofonun CLK hattidir, kullanilmiyor).
 *
 * SPI mod 0 (CPOL = 0, CPHA = 0), 8 bit, MSB once. SCK = 42 MHz / 2^(br + 1).
 * FPGA tarafi SCK'yi 50 MHz ile ornekledigi icin SCK <= ~6 MHz olmalidir
 * (en hizli izinli ayar: SPI_BR_DIV8 = 5,25 MHz).
 *
 * Aktarim yoklamalidir (kesme ve DMA yok). Surucude kilit yoktur; Asama 5'te
 * gpu surucusu mutex ile saracak.
 */

#include "stm32f407_regs.inc"
#include "kernel_layout.h"

        .syntax unified
        .cpu    cortex-m4
        .thumb

        .equ    NSS_SET,   (1 << GPU_PIN_NSS)           /* BSRR: NSS = 1 */
        .equ    NSS_RESET, (1 << (GPU_PIN_NSS + 16))    /* BSRR: NSS = 0 */
        /* NSS kenarindan sonra bekleme: FPGA'nin NSS'yi senkronize etmesi icin
         * (3 x 20 ns yeter). 64 tur, 168 MHz'de yaklasik 1 mikrosaniye. */
        .equ    NSS_DELAY_LOOPS, 64

/*
 * void spi2_init(uint32_t br)
 *   Girdi   : r0 = hiz kodu (SPI_BR_DIV*; 0..7)
 *   Cikti   : yok
 *   Bozar   : r0-r3, r12
 *   Kesme   : guvenli degil (acilista bir kez)
 */
        .section .text.spi2_init, "ax", %progbits
        .global spi2_init
        .type   spi2_init, %function
        .thumb_func
spi2_init:
        push    {r4, lr}
        mov     r4, r0

        /* saatler: GPIOB (AHB1) ve SPI2 (APB1) */
        ldr     r0, =RCC_BASE
        ldr     r1, [r0, #RCC_AHB1ENR]
        orr     r1, r1, #RCC_AHB1ENR_GPIOBEN
        str     r1, [r0, #RCC_AHB1ENR]
        ldr     r1, [r0, #RCC_APB1ENR]
        orr     r1, r1, #RCC_APB1ENR_SPI2EN
        str     r1, [r0, #RCC_APB1ENR]
        ldr     r1, [r0, #RCC_APB1ENR]  /* saat acildiktan sonra kisa bekleme */

        /* NSS: once seviyeyi 1 yap, sonra cikisa cevir (FPGA yanlis cerceve gormesin) */
        ldr     r0, =GPIOB_BASE
        mov     r1, #NSS_SET
        str     r1, [r0, #GPIO_BSRR]
        movs    r1, #GPU_PIN_NSS
        movs    r2, #(GPIO_CFG_MODE_OUT | GPIO_CFG_SPEED_MED)
        bl      gpio_config

        ldr     r0, =GPIOB_BASE
        movs    r1, #GPU_PIN_SCK
        ldr     r2, =(GPIO_CFG_MODE_AF | GPIO_CFG_SPEED_MED | GPIO_CFG_AF(GPU_SPI_AF))
        bl      gpio_config

        ldr     r0, =GPIOB_BASE
        movs    r1, #GPU_PIN_MOSI
        ldr     r2, =(GPIO_CFG_MODE_AF | GPIO_CFG_SPEED_MED | GPIO_CFG_AF(GPU_SPI_AF))
        bl      gpio_config

        /* MISO: FPGA, NSS yuksekken hatti birakir; pull-up bosta kalmasini onler */
        ldr     r0, =GPIOB_BASE
        movs    r1, #GPU_PIN_MISO
        ldr     r2, =(GPIO_CFG_MODE_AF | GPIO_CFG_PULLUP | GPIO_CFG_AF(GPU_SPI_AF))
        bl      gpio_config

        /* KEY_IRQ: giris, pull-down (FPGA bagli degilken 0 okunsun) */
        ldr     r0, =GPIOB_BASE
        movs    r1, #GPU_PIN_KEY_IRQ
        movs    r2, #(GPIO_CFG_MODE_IN | GPIO_CFG_PULLDOWN)
        bl      gpio_config

        /* SPI2: master, yazilimsal NSS (SSM = SSI = 1), mod 0, 8 bit, MSB once */
        ldr     r0, =SPI2_BASE
        movs    r1, #0
        str     r1, [r0, #SPI_CR1]
        str     r1, [r0, #SPI_CR2]
        and     r4, r4, #7
        ldr     r1, =(SPI_CR1_SSM | SPI_CR1_SSI | SPI_CR1_MSTR)
        orr     r1, r1, r4, lsl #SPI_CR1_BR_SHIFT
        str     r1, [r0, #SPI_CR1]
        orr     r1, r1, #SPI_CR1_SPE
        str     r1, [r0, #SPI_CR1]

        pop     {r4, pc}
        .size   spi2_init, . - spi2_init
        .ltorg

/*
 * void spi2_set_speed(uint32_t br)
 *   Girdi   : r0 = hiz kodu (0..7)
 *   Cikti   : yok
 *   Bozar   : r0-r2
 *   Kesme   : guvenli degil; NSS yuksekken (cerceve disinda) cagrilmali
 */
        .section .text.spi2_set_speed, "ax", %progbits
        .global spi2_set_speed
        .type   spi2_set_speed, %function
        .thumb_func
spi2_set_speed:
        ldr     r1, =SPI2_BASE
1:      ldr     r2, [r1, #SPI_SR]
        tst     r2, #SPI_SR_BSY
        bne     1b
        ldr     r2, [r1, #SPI_CR1]
        bic     r2, r2, #SPI_CR1_SPE    /* hiz, SPI kapaliyken degistirilir */
        str     r2, [r1, #SPI_CR1]
        bic     r2, r2, #SPI_CR1_BR_MASK
        and     r0, r0, #7
        orr     r2, r2, r0, lsl #SPI_CR1_BR_SHIFT
        str     r2, [r1, #SPI_CR1]
        orr     r2, r2, #SPI_CR1_SPE
        str     r2, [r1, #SPI_CR1]
        bx      lr
        .size   spi2_set_speed, . - spi2_set_speed
        .ltorg

/*
 * uint8_t spi2_xfer(uint8_t out)
 *   Bir bayt gonderir ve ayni 8 saat darbesinde gelen bayti dondurur.
 *   Girdi   : r0 = gonderilecek bayt
 *   Cikti   : r0 = alinan bayt
 *   Bozar   : r1-r2
 *   Kesme   : guvenli degil (SPI2'yi kullanan baska kod araya girmemeli)
 */
        .section .text.spi2_xfer, "ax", %progbits
        .global spi2_xfer
        .type   spi2_xfer, %function
        .thumb_func
spi2_xfer:
        ldr     r1, =SPI2_BASE
1:      ldr     r2, [r1, #SPI_SR]
        tst     r2, #SPI_SR_TXE
        beq     1b
        uxtb    r0, r0
        str     r0, [r1, #SPI_DR]
2:      ldr     r2, [r1, #SPI_SR]
        tst     r2, #SPI_SR_RXNE
        beq     2b
        ldr     r0, [r1, #SPI_DR]
        uxtb    r0, r0
        bx      lr
        .size   spi2_xfer, . - spi2_xfer
        .ltorg

/*
 * void spi2_select(void)
 *   NSS'yi dusurur (cerceve basi) ve FPGA'nin gormesi icin kisa bekler.
 *   Bozar: r0-r1. Kesme: guvenli (tek BSRR yazmasi).
 */
        .section .text.spi2_select, "ax", %progbits
        .global spi2_select
        .type   spi2_select, %function
        .thumb_func
spi2_select:
        ldr     r0, =GPIOB_BASE
        mov     r1, #NSS_RESET
        str     r1, [r0, #GPIO_BSRR]
        movs    r0, #NSS_DELAY_LOOPS
1:      subs    r0, r0, #1
        bne     1b
        bx      lr
        .size   spi2_select, . - spi2_select
        .ltorg

/*
 * void spi2_deselect(void)
 *   Son baytin hattan cikmasini bekler (BSY = 0), NSS'yi yukseltir (cerceve
 *   sonu) ve bir sonraki cerceveden once kisa bekler.
 *   Bozar: r0-r1. Kesme: guvenli degil.
 */
        .section .text.spi2_deselect, "ax", %progbits
        .global spi2_deselect
        .type   spi2_deselect, %function
        .thumb_func
spi2_deselect:
        ldr     r0, =SPI2_BASE
1:      ldr     r1, [r0, #SPI_SR]
        tst     r1, #SPI_SR_BSY
        bne     1b
        movs    r0, #NSS_DELAY_LOOPS
2:      subs    r0, r0, #1
        bne     2b
        ldr     r0, =GPIOB_BASE
        mov     r1, #NSS_SET
        str     r1, [r0, #GPIO_BSRR]
        movs    r0, #NSS_DELAY_LOOPS
3:      subs    r0, r0, #1
        bne     3b
        bx      lr
        .size   spi2_deselect, . - spi2_deselect
        .ltorg
