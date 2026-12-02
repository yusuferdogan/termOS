/*
 * startup.S — vektor tablosu ve acilis kodu
 *
 * Islemci reset'ten cikinca flash'in basindaki (0x08000000) vektor tablosunun
 * ilk iki sozcugunu okur: [0] = baslangic yigin adresi (MSP), [1] = ilk
 * calisacak fonksiyon (Reset_Handler). Geri kalan girdiler istisna ve kesme
 * isleyicilerinin adresleridir.
 *
 * Reset_Handler, main'den once C'nin bekledigi ortami kurar:
 *   1. .data  : baslangic degeri olan degiskenler flash'tan RAM'e kopyalanir
 *   2. .bss   : baslangic degeri olmayan degiskenler sifirlanir
 *   3. FPU acilir (kod -mfloat-abi=hard ile derleniyor)
 *   4. main() cagrilir
 *
 * Baska dosyada tanimlanmayan butun isleyiciler Default_Handler'a gider.
 * Default_Handler dort LED'i birden yakar ve durur ("beklenmeyen istisna").
 * Sonraki asamalarda SVC, PendSV, SysTick, EXTI isleyicileri ayni adla
 * baska dosyalarda tanimlaninca (.weak sayesinde) bunlarin yerini alir.
 */

#include "stm32f407_regs.inc"

        .syntax unified
        .cpu    cortex-m4
        .thumb

/* Linker script'ten gelen adresler */
        .extern _estack
        .extern _sidata
        .extern _sdata
        .extern _edata
        .extern _sbss
        .extern _ebss
        .extern main

/* STM32F407'de cevre birimi kesmesi sayisi (RM0090 tablo "Vector table", IRQ 0..81) */
        .equ    IRQ_COUNT, 82

/* ------------------------------------------------------------------------ */
        .section .isr_vector, "a", %progbits
        .global g_vectors
        .type   g_vectors, %object
g_vectors:
        .word   _estack                 /*  0 baslangic MSP */
        .word   Reset_Handler           /*  1 */
        .word   NMI_Handler             /*  2 */
        .word   HardFault_Handler       /*  3 */
        .word   MemManage_Handler       /*  4 */
        .word   BusFault_Handler        /*  5 */
        .word   UsageFault_Handler      /*  6 */
        .word   0                       /*  7 ayrilmis */
        .word   0                       /*  8 ayrilmis */
        .word   0                       /*  9 ayrilmis */
        .word   0                       /* 10 ayrilmis */
        .word   SVC_Handler             /* 11 */
        .word   DebugMon_Handler        /* 12 */
        .word   0                       /* 13 ayrilmis */
        .word   PendSV_Handler          /* 14 */
        .word   SysTick_Handler         /* 15 */
        /* 16.. cevre birimi kesmeleri (IRQ 0..81). Adi olanlar asagida;
         * kullanilmayanlar Default_Handler'a gider. */
        .rept   IRQ_EXTI15_10           /* IRQ 0..39 */
        .word   Default_Handler
        .endr
        .word   EXTI15_10_IRQHandler    /* IRQ 40: EXTI hat 10..15 (KEY_IRQ = PB11) */
        .rept   (IRQ_COUNT - IRQ_EXTI15_10 - 1)
        .word   Default_Handler
        .endr
        .size   g_vectors, . - g_vectors

/* ------------------------------------------------------------------------ */
/*
 * Reset_Handler — acilis
 * Girdi: yok. Cikti: yok (donmez). MSP vektor tablosundan yuklenmis gelir.
 */
        .section .text.Reset_Handler, "ax", %progbits
        .global Reset_Handler
        .type   Reset_Handler, %function
        .thumb_func
Reset_Handler:
        /* 1. .data: flash'taki kopyadan RAM'e */
        ldr     r0, =_sidata            /* kaynak (flash) */
        ldr     r1, =_sdata             /* hedef (RAM) */
        ldr     r2, =_edata
1:      cmp     r1, r2
        bhs     2f
        ldr     r3, [r0], #4
        str     r3, [r1], #4
        b       1b

        /* 2. .bss: sifirla */
2:      ldr     r1, =_sbss
        ldr     r2, =_ebss
        movs    r3, #0
3:      cmp     r1, r2
        bhs     4f
        str     r3, [r1], #4
        b       3b

        /* 3. FPU: CP10 ve CP11'e tam erisim (PM0214 4.6.1) */
4:      ldr     r0, =SCB_CPACR
        ldr     r1, [r0]
        orr     r1, r1, #SCB_CPACR_FPU
        str     r1, [r0]
        dsb
        isb

        /* 4. C dunyasina gec */
        bl      main
5:      b       5b                      /* main donerse burada dur */
        .size   Reset_Handler, . - Reset_Handler
        .ltorg

/* ------------------------------------------------------------------------ */
/*
 * Default_Handler — beklenmeyen istisna / kesme
 * Dort LED'i (PD12..PD15) yakar ve sonsuz donguye girer.
 * (HardFault ve benzerleri buraya degil kernel/panic.S'ye gider.)
 */
        .section .text.Default_Handler, "ax", %progbits
        .global Default_Handler
        .type   Default_Handler, %function
        .thumb_func
Default_Handler:
        cpsid   i
        bl      k_leds_all_on
1:      b       1b
        .size   Default_Handler, . - Default_Handler
        .ltorg

/*
 * void k_leds_all_on(void)
 *   Dort LED'i (PD12..PD15) yakar. LED surucusune guvenmez; GPIOD'yi kendisi
 *   acar. Default_Handler ve panik ekrani (kernel/panic.S) kullanir.
 *   Bozar: r0-r1. Yigin kullanmaz. Kesme: guvenli.
 */
        .section .text.k_leds_all_on, "ax", %progbits
        .global k_leds_all_on
        .type   k_leds_all_on, %function
        .thumb_func
k_leds_all_on:
        ldr     r0, =RCC_BASE
        ldr     r1, [r0, #RCC_AHB1ENR]
        orr     r1, r1, #RCC_AHB1ENR_GPIODEN
        str     r1, [r0, #RCC_AHB1ENR]
        ldr     r1, [r0, #RCC_AHB1ENR]  /* saat acildiktan sonra kisa bekleme */
        ldr     r0, =GPIOD_BASE
        ldr     r1, [r0, #GPIO_MODER]
        bic     r1, r1, #0xFF000000     /* PD12..PD15 mod bitleri */
        orr     r1, r1, #0x55000000     /* 01 = cikis */
        str     r1, [r0, #GPIO_MODER]
        mov     r1, #0xF000             /* PD12..PD15 = 1 */
        str     r1, [r0, #GPIO_BSRR]
        bx      lr
        .size   k_leds_all_on, . - k_leds_all_on
        .ltorg

/* Adi olan cekirdek istisnalari: baska yerde tanimlanmazsa Default_Handler */
        .macro  weak_alias name
        .weak   \name
        .thumb_set \name, Default_Handler
        .endm

        weak_alias NMI_Handler
        weak_alias HardFault_Handler
        weak_alias MemManage_Handler
        weak_alias BusFault_Handler
        weak_alias UsageFault_Handler
        weak_alias SVC_Handler
        weak_alias DebugMon_Handler
        weak_alias PendSV_Handler
        weak_alias SysTick_Handler
        weak_alias EXTI15_10_IRQHandler
