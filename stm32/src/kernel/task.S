/*
 * task.S — gorev tablosu, gorev olusturma, cekirdegi baslatma
 *
 * Her gorevin bir TCB'si (32 bayt, ofsetler kernel_layout.h'de) ve kendi
 * yigini vardir. Calismayan bir gorevin butun yazmaclari KENDI YIGININDA
 * durur; TCB yalnizca o yiginin tepesini (TCB_SP) tutar.
 *
 * Yeni gorevin yigini, "daha once calisip kesilmis" gibi hazirlanir: PendSV
 * bu sahte kaydi geri yukleyince gorev giris fonksiyonundan baslar.
 *
 *   yuksek adres   +---------------+  <- yigin tepesi (8'e hizali)
 *                  | xPSR          |  \
 *                  | PC  = giris   |   |
 *                  | LR  = cikis   |   |  donanim cercevesi: istisna girisinde
 *                  | R12           |   |  islemci kendisi saklar / geri yukler
 *                  | R3, R2, R1    |   |
 *                  | R0  = arguman |  /
 *                  | EXC_RETURN    |  \   yazilim cercevesi: PendSV saklar /
 *                  | R11 ... R4    |   |  geri yukler
 *                  | CONTROL       |  /   (bit 0 = 1: gorev ayricaliksiz)
 *   TCB_SP ------> +---------------+
 *                  |  (bos, 0xA5A5A5A5 ile dolu)
 *   TCB_STACK_LO-> | kanarya       |
 *   dusuk adres    +---------------+
 *
 * "cikis": giris fonksiyonu donerse gidilecek yer. Cekirdek gorevinde
 * k_task_exit, kullanici gorevinde sys_exit (svc ile ayni yere varir).
 */

#include "stm32f407_regs.inc"
#include "kernel_layout.h"

        .syntax unified
        .cpu    cortex-m4
        .thumb

        .equ    SW_FRAME_BYTES, 40      /* CONTROL + R4-R11 + EXC_RETURN */
        .equ    SWF_CONTROL, 0
        .equ    SWF_R4, 4               /* R4..R11: 4, 8, ... 32 */
        .equ    SWF_EXC_RETURN, 36
        .equ    HW_FRAME_BYTES, 32      /* R0-R3, R12, LR, PC, xPSR */
        .equ    FRAME_BYTES, (SW_FRAME_BYTES + HW_FRAME_BYTES)
        .equ    TICK_HZ, 1000

/* ---- cekirdek verisi ---- */
        .section .bss.k_data, "aw", %nobits
        .balign 4
        .global k_tasks
        .global k_current
        .global k_ticks
        .global k_started
        .global k_stack_fault
        .global k_task_ticks
k_tasks:        .space  OS_MAX_TASKS * TCB_SIZE /* gorev tablosu */
k_current:      .space  4       /* calisan gorevin TCB adresi */
k_ticks:        .space  4       /* acilistan beri gecen tick (ms) */
k_started:      .space  4       /* os_start cagrildi mi */
k_stack_fault:  .space  4       /* yigini tasan gorevin numarasi + 1 (0 = yok) */
k_task_ticks:   .space  OS_MAX_TASKS * 4        /* gorev basina: calisirken gecen tick sayisi (top) */

        .section .ccm_bss.k_idle_stack, "aw", %nobits
        .balign 8
k_idle_stack:   .space  OS_IDLE_STACK_BYTES

        .section .rodata.k_idle_name, "a", %progbits
k_idle_name:    .asciz  "idle"

/*
 * void os_init(uint32_t core_hz)
 *   Cekirdegi hazirlar: istisna oncelikleri, SysTick periyodu (henuz
 *   calistirmaz), bosta gorevi. Baska gorev olusturmadan once cagrilir.
 *   Girdi   : r0 = cekirdek saati (Hz)
 *   Bozar   : r0-r3, r12
 *   Kesme   : acilista bir kez
 */
        .section .text.os_init, "ax", %progbits
        .global os_init
        .type   os_init, %function
        .thumb_func
os_init:
        push    {r4, lr}

        /* SysTick: 1 ms periyot; os_start'ta calistirilacak */
        mov     r1, #TICK_HZ
        udiv    r0, r0, r1
        subs    r0, r0, #1
        ldr     r1, =SYST_CSR
        movs    r2, #0
        str     r2, [r1]
        ldr     r1, =SYST_RVR
        str     r0, [r1]
        ldr     r1, =SYST_CVR
        str     r2, [r1]

        /* PendSV ve SysTick en dusuk oncelikte: baska hicbir kesmeyi bolmezler */
        ldr     r1, =SCB_SHPR3
        ldr     r2, [r1]
        ldr     r3, =SCB_SHPR3_LOWEST
        orrs    r2, r2, r3
        str     r2, [r1]

        /* CCM RAM saati (gorev yiginlari orada) */
        ldr     r1, =RCC_BASE
        ldr     r2, [r1, #RCC_AHB1ENR]
        orr     r2, r2, #RCC_AHB1ENR_CCMDATARAMEN
        str     r2, [r1, #RCC_AHB1ENR]
        ldr     r2, [r1, #RCC_AHB1ENR]

        /* bosta gorevi: yuva 0, en dusuk oncelik, her zaman hazir */
        sub     sp, sp, #8
        ldr     r0, =k_idle_stack
        str     r0, [sp, #0]
        mov     r0, #OS_IDLE_STACK_BYTES
        str     r0, [sp, #4]
        ldr     r0, =k_idle
        movs    r1, #0
        movs    r2, #OS_PRIO_IDLE
        ldr     r3, =k_idle_name
        bl      os_task_create
        add     sp, sp, #8

        /* os_start'a kadar "calisan gorev" bosta gorevidir (mutex sahibi olarak
         * gecerli bir adres gerekir) */
        ldr     r0, =k_tasks
        ldr     r1, =k_current
        str     r0, [r1]
        pop     {r4, pc}
        .size   os_init, . - os_init
        .ltorg

/*
 * int os_task_create(void (*entry)(void *), void *arg, uint32_t prio,
 *                    const char *name, uint32_t *stack, uint32_t stack_bytes)
 *   Bos bir yuvaya gorev kurar ve READY yapar.
 *   Girdi   : r0 = giris fonksiyonu, r1 = argumani,
 *             r2 = oncelik (OS_PRIO_*); OS_TASK_USER ile VEYA'lanirsa gorev
 *                  ayricaliksiz baslar, r3 = ad,
 *             [sp] = yigin belleginin en dusuk adresi (4'e hizali),
 *             [sp + 4] = yigin boyutu (bayt)
 *   Cikti   : r0 = gorev numarasi (0..7), bos yuva yoksa -1
 *   Bozar   : r1-r3, r12
 *   Kesme   : kesme icinden cagrilmaz; gorevden ya da acilistan cagrilir.
 *             Tablo degisirken kesmeler kapatilir.
 */
        .section .text.os_task_create, "ax", %progbits
        .global os_task_create
        .type   os_task_create, %function
        .thumb_func
os_task_create:
        push    {r4, r5, r6, r7, r8, lr}        /* 24 bayt: yigin argumanlari sp + 24'te */
        ldr     r4, [sp, #24]           /* r4 = yigin tabani */
        ldr     r5, [sp, #28]           /* r5 = boyut */
        cpsid   i

        /* bos yuva ara */
        ldr     r6, =k_tasks            /* r6 = TCB */
        movs    r7, #0                  /* r7 = yuva numarasi */
1:      ldrb    r12, [r6, #TCB_STATE]
        cmp     r12, #TASK_FREE
        beq     2f
        adds    r6, r6, #TCB_SIZE
        adds    r7, r7, #1
        cmp     r7, #OS_MAX_TASKS
        blo     1b
        cpsie   i
        mvn     r0, #0                  /* yer yok */
        pop     {r4, r5, r6, r7, r8, pc}

        /* yigini desenle doldur, en alta kanarya koy */
2:      add     r8, r4, r5
        bic     r8, r8, #7              /* r8 = yigin tepesi (8'e hizali) */
        ubfx    r5, r2, #OS_TASK_USER_BIT, #1   /* r5 = 1: kullanici gorevi (boyut artik gerekmez) */
        and     r2, r2, #OS_PRIO_HIGH   /* oncelik 0..3 (k_rr_last dizisinin boyu) */
        ldr     r12, =k_task_ticks
        mov     lr, #0
        str     lr, [r12, r7, lsl #2]   /* yuva yeniden kullaniliyorsa sayac sifirdan baslar */
        ldr     r12, =STACK_FILL
        mov     lr, r4
3:      str     r12, [lr], #4
        cmp     lr, r8
        blo     3b
        ldr     r12, =STACK_CANARY
        str     r12, [r4]

        /* sahte kayit: once yazilim cercevesi (dusuk adres), sonra donanim cercevesi */
        sub     lr, r8, #FRAME_BYTES    /* lr = gorevin kayitli SP'si */
        str     r5,  [lr, #SWF_CONTROL] /* ayricalik biti */
        movs    r12, #0
        str     r12, [lr, #(SWF_R4 + 0)]        /* R4 */
        str     r12, [lr, #(SWF_R4 + 4)]        /* R5 */
        str     r12, [lr, #(SWF_R4 + 8)]        /* R6 */
        str     r12, [lr, #(SWF_R4 + 12)]       /* R7 */
        str     r12, [lr, #(SWF_R4 + 16)]       /* R8 */
        str     r12, [lr, #(SWF_R4 + 20)]       /* R9 */
        str     r12, [lr, #(SWF_R4 + 24)]       /* R10 */
        str     r12, [lr, #(SWF_R4 + 28)]       /* R11 */
        str     r1,  [lr, #(SW_FRAME_BYTES + HWF_R0)]           /* R0 = arguman */
        str     r12, [lr, #(SW_FRAME_BYTES + HWF_R0 + 4)]       /* R1 */
        str     r12, [lr, #(SW_FRAME_BYTES + HWF_R0 + 8)]       /* R2 */
        str     r12, [lr, #(SW_FRAME_BYTES + HWF_R0 + 12)]      /* R3 */
        str     r12, [lr, #(SW_FRAME_BYTES + HWF_R12)]          /* R12 */
        ldr     r12, =EXC_RETURN_THREAD_PSP
        str     r12, [lr, #SWF_EXC_RETURN]
        ldr     r12, =k_task_exit       /* giris fonksiyonu donerse buraya gelir */
        cmp     r5, #0
        it      ne
        ldrne   r12, =sys_exit          /* kullanici gorevi k_task_exit'i dogrudan calistiramaz */
        str     r12, [lr, #(SW_FRAME_BYTES + HWF_LR)]
        bic     r0, r0, #1
        str     r0,  [lr, #(SW_FRAME_BYTES + HWF_PC)]   /* PC = giris (yigindaki PC'de bit 0 = 0) */
        mov     r12, #XPSR_THUMB
        str     r12, [lr, #(SW_FRAME_BYTES + HWF_PC + 4)]       /* xPSR: yalnizca Thumb biti */

        /* TCB */
        str     lr, [r6, #TCB_SP]
        strb    r2, [r6, #TCB_PRIO]
        strb    r7, [r6, #TCB_ID]
        movs    r12, #OS_SLICE_TICKS
        strb    r12, [r6, #TCB_SLICE]
        movs    r12, #0
        str     r12, [r6, #TCB_WAKE]
        str     r12, [r6, #TCB_WAIT]
        str     r12, [r6, #TCB_MSG]
        str     r4, [r6, #TCB_STACK_LO]
        sub     r12, r8, r4
        str     r12, [r6, #TCB_STACK_SIZE]
        str     r3, [r6, #TCB_NAME]
        movs    r12, #TASK_READY
        strb    r12, [r6, #TCB_STATE]   /* en son: artik zamanlanabilir */

        /* cekirdek calisiyorsa zamanlayiciyi cagir (yeni gorev daha oncelikli olabilir) */
        ldr     r12, =k_started
        ldr     r12, [r12]
        cmp     r12, #0
        beq     4f
        ldr     r12, =SCB_ICSR
        mov     r0, #SCB_ICSR_PENDSVSET
        str     r0, [r12]
4:      cpsie   i
        isb
        mov     r0, r7
        pop     {r4, r5, r6, r7, r8, pc}
        .size   os_task_create, . - os_task_create
        .ltorg

/*
 * void os_start(void)  — donmez
 *   Zamanlayiciyi baslatir ve en oncelikli hazir goreve atlar.
 *
 *   Ilk gorev bir istisnadan donulerek degil, elle baslatilir:
 *     1. gorevin yazilim cercevesi atlanir (R4-R11 zaten 0, onemli degil);
 *        yalnizca CONTROL sozcugu (ayricalik biti) okunur
 *     2. PSP donanim cercevesine ayarlanir, islemci PSP kullanmaya gecirilir
 *     3. donanim cercevesi elle pop edilir ve giris fonksiyonuna dallanilir
 *   MSP basa sarilir; bundan sonra yalnizca kesmeler MSP'yi kullanir.
 */
        .section .text.os_start, "ax", %progbits
        .global os_start
        .type   os_start, %function
        .thumb_func
os_start:
        cpsid   i
        ldr     r0, =_estack
        msr     msp, r0                 /* main'in yiginina artik donulmeyecek */

        ldr     r0, =k_started
        movs    r1, #1
        str     r1, [r0]

        bl      k_sched_pick            /* r0 = ilk gorevin TCB'si */
        ldr     r1, =k_current
        str     r0, [r1]
        ldr     r0, [r0, #TCB_SP]
        ldr     r6, [r0, #SWF_CONTROL]  /* r6 = ilk gorevin ayricalik biti */
        adds    r0, r0, #SW_FRAME_BYTES /* yazilim cercevesini atla */
        msr     psp, r0
        movs    r0, #CONTROL_USE_PSP
        msr     control, r0             /* thread modu artik PSP kullanir (simdilik ayricalikli) */
        isb

        /* SysTick: islemci saati, kesme acik, calis */
        ldr     r0, =SYST_CSR
        movs    r1, #(SYST_CSR_CLKSOURCE | SYST_CSR_TICKINT | SYST_CSR_ENABLE)
        str     r1, [r0]

        pop     {r0, r1, r2, r3, r12, lr}       /* R0 = arguman, LR = cikis adresi */
        pop     {r4, r5}                /* r4 = PC, r5 = xPSR (kullanilmaz) */
        orr     r4, r4, #1              /* Thumb */
        orr     r6, r6, #CONTROL_USE_PSP
        cpsie   i
        msr     control, r6             /* en son: ilk gorev kullanici goreviyse ayricaligi birak */
        isb
        bx      r4
        .size   os_start, . - os_start
        .ltorg

/*
 * k_task_exit — giris fonksiyonu donen gorevin vardigi yer
 *   Yuvayi bosaltir ve islemciyi birakir; bir daha calismaz.
 */
        .section .text.k_task_exit, "ax", %progbits
        .global k_task_exit
        .type   k_task_exit, %function
        .thumb_func
k_task_exit:
        cpsid   i
        ldr     r0, =k_current
        ldr     r0, [r0]
        movs    r1, #TASK_FREE
        strb    r1, [r0, #TCB_STATE]
        ldr     r0, =SCB_ICSR
        mov     r1, #SCB_ICSR_PENDSVSET
        str     r1, [r0]
        cpsie   i
        isb
1:      b       1b                      /* buraya gelinmez */
        .size   k_task_exit, . - k_task_exit
        .ltorg

/*
 * k_idle — bosta gorevi: calisacak baska gorev yokken islemciyi uyutur
 */
        .section .text.k_idle, "ax", %progbits
        .type   k_idle, %function
        .thumb_func
k_idle:
1:      wfi
        b       1b
        .size   k_idle, . - k_idle

/*
 * uint32_t os_task_stack_used(uint32_t id)
 *   Gorevin yigininda simdiye kadar en fazla kac bayt kullanildigini olcer
 *   (alttan baslayip doldurma deseni bozulmamis sozcukleri sayar).
 *   Girdi   : r0 = gorev numarasi
 *   Cikti   : r0 = kullanilan bayt; yuva bossa ya da numara gecersizse 0
 *   Bozar   : r1-r3, r12
 *   Kesme   : guvenli (yalnizca okur)
 */
        .section .text.os_task_stack_used, "ax", %progbits
        .global os_task_stack_used
        .type   os_task_stack_used, %function
        .thumb_func
os_task_stack_used:
        cmp     r0, #OS_MAX_TASKS
        bhs     3f
        ldr     r1, =k_tasks
        add     r1, r1, r0, lsl #5      /* TCB_SIZE = 32 */
        ldrb    r2, [r1, #TCB_STATE]
        cmp     r2, #TASK_FREE
        beq     3f
        ldr     r2, [r1, #TCB_STACK_LO]
        ldr     r3, [r1, #TCB_STACK_SIZE]
        add     r3, r3, r2              /* r3 = tepe */
        adds    r2, r2, #4              /* kanaryayi atla */
        ldr     r12, =STACK_FILL
1:      cmp     r2, r3
        bhs     2f
        ldr     r0, [r2]
        cmp     r0, r12
        bne     2f
        adds    r2, r2, #4
        b       1b
2:      subs    r0, r3, r2
        bx      lr
3:      movs    r0, #0
        bx      lr
        .size   os_task_stack_used, . - os_task_stack_used
        .ltorg

/*
 * uint32_t os_current_id(void)
 *   Cikti: r0 = calisan gorevin numarasi. Bozar: yok. Kesme: guvenli.
 */
        .section .text.os_current_id, "ax", %progbits
        .global os_current_id
        .type   os_current_id, %function
        .thumb_func
os_current_id:
        ldr     r0, =k_current
        ldr     r0, [r0]
        ldrb    r0, [r0, #TCB_ID]
        bx      lr
        .size   os_current_id, . - os_current_id
        .ltorg
