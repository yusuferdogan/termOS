/*
 * sched.S — zamanlayici: SysTick (tick), gorev secimi, PendSV (baglam degisimi)
 *
 * Akis:
 *   SysTick (1 kHz)  -> uyuyanlari sayar, zaman dilimini azaltir; gorev
 *                       degismesi gerekiyorsa PendSV'yi "beklemeye alir"
 *   PendSV           -> calisan gorevin yazmaclarini yiginina kaydeder,
 *                       k_sched_pick ile siradakini secer, onunkileri yukler
 *
 * Baglam degisimi neden PendSV'de: PendSV en dusuk oncelikli istisnadir;
 * ancak baska hicbir kesme calismiyorken girer. Boylece gorev degisimi
 * hicbir zaman baska bir kesme isleyicisinin ortasinda olmaz.
 *
 * Kim neyi saklar:
 *   Islemci (istisna girisinde, gorevin yiginina): R0-R3, R12, LR, PC, xPSR
 *       (+ gorev FPU kullandiysa S0-S15 ve FPSCR icin yer)
 *   PendSV (elle): CONTROL (gorevin ayricalik biti), R4-R11, EXC_RETURN
 *       (+ gorev FPU kullandiysa S16-S31)
 * Ayrintili anlatim ve diyagram: docs/KERNEL.md
 */

#include "stm32f407_regs.inc"
#include "kernel_layout.h"

        .syntax unified
        .cpu    cortex-m4
        .fpu    fpv4-sp-d16
        .thumb

/*
 * k_sched_pick — siradaki gorevi sec
 *   Kural: hazir (READY) gorevler icinde onceligi en yuksek olan. Calisan
 *   gorev o oncelikteyse ve zaman dilimi bitmediyse o devam eder. Aksi halde,
 *   o oncelikte EN SON CALISANDAN sonraki yuvadan baslayarak ilk bulunan
 *   hazir gorev secilir (round-robin). "En son calisan" her
 *   oncelik icin ayri tutulur (k_rr_last); boylece dusuk oncelikli gorevler,
 *   araya yuksek oncelikli bir gorev girip ciktiginda da sirayi korur.
 *   Bosta gorevi her zaman hazir oldugu icin sonuc hic bos olmaz.
 *   Girdi   : yok
 *   Cikti   : r0 = secilen TCB
 *   Bozar   : r1-r3, r12
 *   Kesme   : kesmeler kapaliyken cagrilir
 */
        .section .bss.k_rr_last, "aw", %nobits
k_rr_last:      .space  4               /* oncelik basina en son secilen yuva */

        .section .text.k_sched_pick, "ax", %progbits
        .global k_sched_pick
        .type   k_sched_pick, %function
        .thumb_func
k_sched_pick:
        push    {r4, r5}
        ldr     r4, =k_tasks

        /* 1. gecis: hazir gorevler icindeki en yuksek oncelik -> r3 */
        mvn     r3, #0                  /* -1: henuz yok */
        movs    r2, #OS_MAX_TASKS
        mov     r12, r4
1:      ldrb    r5, [r12, #TCB_STATE]
        cmp     r5, #TASK_READY
        bne     2f
        ldrb    r5, [r12, #TCB_PRIO]
        cmp     r5, r3                  /* isaretli karsilastirma */
        it      gt
        movgt   r3, r5
2:      adds    r12, r12, #TCB_SIZE
        subs    r2, r2, #1
        bne     1b

        /* Calisan gorev hala hazirsa, onceligi en yuksekse ve zaman dilimi
         * bitmediyse devam eder. (Baska bir gorevin uyanmasi, ayni oncelikteki
         * calisan gorevin dilimini yarida kesmez.) */
        ldr     r0, =k_current
        ldr     r0, [r0]
        ldrb    r5, [r0, #TCB_STATE]
        cmp     r5, #TASK_READY
        bne     6f
        ldrb    r5, [r0, #TCB_PRIO]
        cmp     r5, r3
        bne     6f
        ldrb    r5, [r0, #TCB_SLICE]
        cbz     r5, 6f
        pop     {r4, r5}
        bx      lr

        /* 2. gecis: o oncelikte, en son calisandan sonraki ilk hazir gorev */
6:      ldr     r0, =k_rr_last
        ldrb    r1, [r0, r3]            /* r1 = bu oncelikte en son secilen yuva */
        movs    r2, #OS_MAX_TASKS
3:      adds    r1, r1, #1
        and     r1, r1, #(OS_MAX_TASKS - 1)
        add     r12, r4, r1, lsl #5     /* TCB_SIZE = 32 */
        ldrb    r5, [r12, #TCB_STATE]
        cmp     r5, #TASK_READY
        bne     4f
        ldrb    r5, [r12, #TCB_PRIO]
        cmp     r5, r3
        beq     5f
4:      subs    r2, r2, #1
        bne     3b
        mov     r12, r4                 /* buraya gelinmez; yine de bosta gorevine dus */
        movs    r1, #0
        movs    r3, #0
5:      strb    r1, [r0, r3]
        mov     r0, r12
        pop     {r4, r5}
        bx      lr
        .size   k_sched_pick, . - k_sched_pick
        .ltorg

/*
 * SysTick_Handler — 1 ms'lik cekirdek tick'i
 *   - k_ticks'i artirir
 *   - uyuyan ve sureli bekleyen gorevlerin sayaclarini azaltir; sifira
 *     ulasani READY yapar (sureli beklemede TCB_MSG = 1: zaman asimi)
 *   - calisan gorevin CPU sayacini (k_task_ticks) artirir
 *   - calisan gorevin zaman dilimini azaltir
 *   - bir gorev uyandiysa ya da dilim bittiyse PendSV'yi beklemeye alir
 *   Bozar: r0-r3, r12 (islemci zaten sakladi)
 */
        .section .text.SysTick_Handler, "ax", %progbits
        .global SysTick_Handler
        .type   SysTick_Handler, %function
        .thumb_func
SysTick_Handler:
        cpsid   i
        ldr     r0, =k_ticks
        ldr     r1, [r0]
        adds    r1, r1, #1
        str     r1, [r0]

        ldr     r0, =k_tasks            /* r0 = TCB */
        movs    r1, #OS_MAX_TASKS       /* r1 = kalan yuva */
        movs    r12, #0                 /* r12 = gorev degisimi gerekli mi */
1:      ldrb    r2, [r0, #TCB_STATE]
        cmp     r2, #TASK_SLEEPING
        beq     2f
        cmp     r2, #TASK_BLOCKED
        bne     4f
2:      ldr     r3, [r0, #TCB_WAKE]
        cbz     r3, 4f                  /* 0 = suresiz bekleme */
        subs    r3, r3, #1
        str     r3, [r0, #TCB_WAKE]
        bne     4f
        /* sure doldu */
        cmp     r2, #TASK_BLOCKED
        bne     3f
        movs    r3, #1
        str     r3, [r0, #TCB_MSG]      /* zaman asimi */
        movs    r3, #0
        str     r3, [r0, #TCB_WAIT]
3:      movs    r3, #TASK_READY
        strb    r3, [r0, #TCB_STATE]
        movs    r12, #1
4:      adds    r0, r0, #TCB_SIZE
        subs    r1, r1, #1
        bne     1b

        /* CPU hesabi: bu tick, o anda calisan gorevin hanesine yazilir (ornekleme) */
        ldr     r0, =k_current
        ldr     r0, [r0]
        ldrb    r1, [r0, #TCB_ID]
        ldr     r2, =k_task_ticks
        ldr     r3, [r2, r1, lsl #2]
        adds    r3, r3, #1
        str     r3, [r2, r1, lsl #2]

        /* zaman dilimi (r0 = calisan gorevin TCB'si) */
        ldrb    r1, [r0, #TCB_SLICE]
        cbz     r1, 5f
        subs    r1, r1, #1
        strb    r1, [r0, #TCB_SLICE]
        bne     6f
5:      movs    r12, #1                 /* dilim bitti */

6:      cmp     r12, #0
        beq     7f
        ldr     r0, =SCB_ICSR
        mov     r1, #SCB_ICSR_PENDSVSET
        str     r1, [r0]
7:      cpsie   i
        bx      lr
        .size   SysTick_Handler, . - SysTick_Handler
        .ltorg

/*
 * PendSV_Handler — baglam degisimi
 *
 * Girildiginde islemci, calisan gorevin yiginina (PSP) R0-R3, R12, LR, PC ve
 * xPSR'yi zaten kaydetmistir. LR'de EXC_RETURN vardir; bit 4'u 0 ise gorev FPU
 * kullanmistir ve yiginda S0-S15 + FPSCR icin de yer ayrilmistir.
 */
        .section .text.PendSV_Handler, "ax", %progbits
        .global PendSV_Handler
        .type   PendSV_Handler, %function
        .thumb_func
PendSV_Handler:
        cpsid   i                       /* gorev tablosu degisirken kesme girmesin */

        /* --- 1. calisan gorevin kalan yazmaclarini KENDI yiginina kaydet --- */
        mrs     r0, psp                 /* r0 = gorevin yigin isaretcisi */
        tst     lr, #EXC_RETURN_NO_FPU_BIT
        it      eq
        vstmdbeq r0!, {s16-s31}         /* FPU kullandiysa: islemcinin saklamadigi yari */
        mrs     r3, control             /* bit 0: bu gorev ayricaliksiz mi */
        stmdb   r0!, {r3-r11, lr}       /* CONTROL, R4-R11 ve EXC_RETURN */

        ldr     r1, =k_current
        ldr     r2, [r1]                /* r2 = calisan gorevin TCB'si */
        str     r0, [r2, #TCB_SP]       /* yiginin yeni tepesini TCB'ye yaz */

        /* --- 2. yigin denetimi: kanarya yerinde mi, SP sinirin ustunde mi --- */
        ldr     r3, [r2, #TCB_STACK_LO]
        cmp     r0, r3
        bls     1f
        ldr     r12, [r3]
        ldr     r3, =STACK_CANARY
        cmp     r12, r3
        beq     2f
1:      movs    r3, #TASK_FAULT         /* tasma: gorevi durdur ve kaydet */
        strb    r3, [r2, #TCB_STATE]
        ldrb    r3, [r2, #TCB_ID]
        adds    r3, r3, #1
        ldr     r12, =k_stack_fault
        str     r3, [r12]

        /* --- 3. siradaki gorevi sec --- */
2:      bl      k_sched_pick            /* r0 = yeni TCB (LR bozulur; asagida yuklenecek) */
        ldr     r1, =k_current
        str     r0, [r1]
        ldrb    r3, [r0, #TCB_SLICE]
        cbnz    r3, 3f                  /* dilimi yarida kesilmis gorev kalanla devam eder */
        movs    r3, #OS_SLICE_TICKS
        strb    r3, [r0, #TCB_SLICE]    /* dilimi bitmis gorev yeni bir dilim alir */
3:

        /* --- 4. yeni gorevin yazmaclarini ONUN yiginindan yukle --- */
        ldr     r0, [r0, #TCB_SP]
        ldmia   r0!, {r3-r11, lr}       /* CONTROL, R4-R11 ve onun EXC_RETURN'u */
        mrs     r12, control            /* yalnizca ayricalik bitini degistir */
        bic     r12, r12, #CONTROL_NPRIV
        and     r3, r3, #CONTROL_NPRIV
        orr     r12, r12, r3
        msr     control, r12            /* donuste thread modu bu gorevin ayricaligiyla calisir */
        tst     lr, #EXC_RETURN_NO_FPU_BIT
        it      eq
        vldmiaeq r0!, {s16-s31}
        msr     psp, r0                 /* PSP artik yeni gorevin donanim cercevesini gosterir */

        cpsie   i
        bx      lr                      /* istisnadan don: islemci R0-R3, R12, LR, PC, xPSR'yi
                                         * yeni gorevin yigininden kendisi yukler */
        .size   PendSV_Handler, . - PendSV_Handler
        .ltorg
