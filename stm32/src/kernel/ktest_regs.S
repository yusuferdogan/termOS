/*
 * ktest_regs.S — baglam degisimi oz-testi (yazmac butunlugu)
 *
 * PendSV'nin elle sakladigi yazmaclarin (R4-R11 ve FPU'nun S16-S31'i) gorev
 * degisimlerinden bozulmadan ciktigini sinar. Bu test C ile yazilamaz, cunku
 * belirli yazmaclara belirli degerlerin konmasi gerekir.
 *
 * Iki ayri gorev bu fonksiyonu FARKLI tohumlarla calistirir. Her biri
 * yazmaclarini kendi desenine kurar, sonra dongude os_yield ile islemciyi
 * digerine birakir ve geri gelince desenin durup durmadigina bakar. PendSV
 * bir yazmaci saklamayi/yuklemeyi atlarsa ya da iki gorevin kayitlarini
 * karistirirsa, gorev kendi yazmacinda digerinin desenini gorur.
 *
 * FPU yazmaclarina yazildigi icin gorev "FPU kullanan gorev" olur; boylece
 * PendSV'nin FPU'lu yolu (S16-S31 saklama, EXC_RETURN bit 4) da calisir.
 */

#include "kernel_layout.h"

        .syntax unified
        .cpu    cortex-m4
        .fpu    fpv4-sp-d16
        .thumb

        .equ    ARG_SEED,   0
        .equ    ARG_LOOPS,  4
        .equ    ARG_DONE,   8
        .equ    ARG_ERRORS, 12

        /* yerel degiskenler (vpush'tan sonraki sp'ye gore) */
        .equ    LOC_ARG,   64
        .equ    LOC_LOOPS, 68

/*
 * void ktest_regs_worker(void *arg)
 *   Girdi   : r0 = ktest_regs_arg_t adresi
 *   Cikti   : arg->done = 1; bozulma gorulduyse arg->errors artar
 *   Bozar   : r0-r3, r12 (R4-R11 ve S16-S31 kullanilir ama geri yuklenir)
 *   Kesme   : yalnizca gorev olarak calistirilir
 */
        .section .text.ktest_regs_worker, "ax", %progbits
        .global ktest_regs_worker
        .type   ktest_regs_worker, %function
        .thumb_func
ktest_regs_worker:
        push    {r4-r11, lr}            /* 36 bayt */
        sub     sp, sp, #12             /* 2 yerel + hizalama: toplam 48 */
        vpush   {s16-s31}               /* 64 bayt: toplam 112 (8'e hizali) */
        str     r0, [sp, #LOC_ARG]
        ldr     r1, [r0, #ARG_LOOPS]
        str     r1, [sp, #LOC_LOOPS]
        ldr     r1, [r0, #ARG_SEED]     /* r1 = tohum */

        /* desen: R<n> = tohum + n, S<n> = tohum + n (bit deseni olarak) */
        add     r4,  r1, #4
        add     r5,  r1, #5
        add     r6,  r1, #6
        add     r7,  r1, #7
        add     r8,  r1, #8
        add     r9,  r1, #9
        add     r10, r1, #10
        add     r11, r1, #11
        .irp    n, 16, 17, 18, 19, 20, 21, 22, 23, 24, 25, 26, 27, 28, 29, 30, 31
        add     r2, r1, #\n
        vmov    s\n, r2
        .endr

1:      bl      os_yield                /* diger goreve gec; R4-R11 ve S16-S31 korunmali */

        ldr     r0, [sp, #LOC_ARG]
        ldr     r1, [r0, #ARG_SEED]
        .irp    n, 4, 5, 6, 7, 8, 9, 10, 11
        add     r2, r1, #\n
        cmp     r\n, r2
        bne     3f
        .endr
        .irp    n, 16, 17, 18, 19, 20, 21, 22, 23, 24, 25, 26, 27, 28, 29, 30, 31
        add     r2, r1, #\n
        vmov    r3, s\n
        cmp     r3, r2
        bne     3f
        .endr

        ldr     r2, [sp, #LOC_LOOPS]
        subs    r2, r2, #1
        str     r2, [sp, #LOC_LOOPS]
        bne     1b

2:      ldr     r0, [sp, #LOC_ARG]
        movs    r1, #1
        str     r1, [r0, #ARG_DONE]
        vpop    {s16-s31}
        add     sp, sp, #12
        pop     {r4-r11, pc}

3:      ldr     r0, [sp, #LOC_ARG]      /* bozulma */
        ldr     r1, [r0, #ARG_ERRORS]
        adds    r1, r1, #1
        str     r1, [r0, #ARG_ERRORS]
        b       2b
        .size   ktest_regs_worker, . - ktest_regs_worker
