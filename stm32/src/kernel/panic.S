/*
 * panic.S — hata istisnalari ve panik ekrani
 *
 * Islemci yapamayacagi bir sey istendiginde (tanimsiz komut, gecersiz adrese
 * erisim, ...) calisan kodu yarida keser ve HardFault istisnasina girer.
 * (BusFault / UsageFault / MemManage ayrica acilmadigi icin onlar da
 * HardFault'a "yukseltilir"; dort isleyici de ayni yere gelir.)
 *
 * Istisna girisinde islemci, kesilen kodun R0-R3, R12, LR, PC ve xPSR'sini o
 * kodun yiginina kendisi kaydeder; PC = hataya yol acan komutun adresidir.
 * Buradaki kod:
 *   1. o kaydi ve geri kalan yazmaclari k_panic_info'ya kopyalar,
 *   2. hata durum yazmaclarini (CFSR, HFSR, BFAR, MMFAR) okur,
 *   3. dort LED'i yakar,
 *   4. ekrani maviye boyayip dokumu yazar (once RAM'deki k_panic_text'e,
 *      sonra oradan FPGA'ya; ST-LINK ile de okunabilsin diye),
 *   5. durur. Geri donus yoktur; kart RESET dugmesiyle yeniden baslar.
 *
 * Calisan gorev hangisi olursa olsun (kullanici ya da cekirdek) sistemin
 * tamami durur: MPU olmadigi icin hatali gorevin bellegin neresini bozdugu
 * bilinemez, yalnizca o gorevi oldurmek guvenli olmazdi.
 *
 * Ekrana gorev kilidi (gpu_mutex) ALINMADAN, gpu.S'nin kilitsiz govdeleriyle
 * yazilir: kilit, hataya dusen ya da yarida kesilen bir gorevde kalmis
 * olabilir. Kesmeler kapalidir, baska hicbir kod calismaz.
 */

#include "stm32f407_regs.inc"
#include "kernel_layout.h"

        .syntax unified
        .cpu    cortex-m4
        .thumb

/* ---- k_panic_info alanlari (hepsi u32) ---- */
        .equ    PI_R0,          0       /* R0, R1, R2, R3, R12, LR, PC, xPSR: islemcinin kaydi */
        .equ    PI_R1,          4
        .equ    PI_R2,          8
        .equ    PI_R3,          12
        .equ    PI_R12,         16
        .equ    PI_LR,          20
        .equ    PI_PC,          24
        .equ    PI_XPSR,        28
        .equ    PI_R4,          32      /* R4..R11: 32, 36, ... 60 */
        .equ    PI_SP,          64      /* hatadan onceki yigin isaretcisi */
        .equ    PI_EXC_RETURN,  68
        .equ    PI_CFSR,        72
        .equ    PI_HFSR,        76
        .equ    PI_MMFAR,       80
        .equ    PI_BFAR,        84
        .equ    PI_CONTROL,     88
        .equ    PI_TASK,        92      /* calisan gorevin numarasi; PANIC_NO_TASK = yok */
        .equ    PI_FRAME_OK,    96      /* 1: islemcinin kaydi okunabildi */
        .equ    PI_EXC_NO,      100     /* istisna numarasi (3 = HardFault) */
        .equ    PI_DONE,        104     /* 1: ekran yazildi */
        .equ    PI_SIZE,        108

        .equ    PANIC_NO_TASK,  0xFF
        .equ    HW_FRAME_BYTES, 32      /* R0-R3, R12, LR, PC, xPSR */
        .equ    FPU_FRAME_BYTES, 72     /* S0-S15, FPSCR + 1 bos sozcuk (PM0214 2.3.7 "Exception entry") */
        .equ    XPSR_STKALIGN,  (1 << 9)        /* 1: islemci yigini hizalamak icin 4 bayt ekledi */
        .equ    EXC_RETURN_THREAD_BIT, 0x08     /* bit 3 = 0: hata bir kesme isleyicisinde oldu */
        .equ    NAME_CHECK_BYTES, 16

/* ---- ekran yerlesimi ---- */
        .equ    PANIC_ROWS,     16      /* k_panic_text satir sayisi */
        .equ    PANIC_TOP_ROW,  1       /* ekranda ilk satirin y'si */
        .equ    PANIC_ATTR,       GPU_ATTR(COL_WHITE, COL_BLUE)
        .equ    PANIC_TITLE_ATTR, GPU_ATTR(COL_BLUE, COL_WHITE)
        .equ    PT_MAX,         76      /* pt_puts bir seferde en fazla bu kadar karakter yazar */
        .equ    ROW_TITLE,      0
        .equ    ROW_REASON,     2
        .equ    ROW_TASK,       3
        .equ    ROW_REGS,       5       /* 5..10 */
        .equ    ROW_NOTE,       12
        .equ    ROW_NOTE2,      13
        .equ    ROW_RESET,      15
        .equ    COL_LEFT,       2
        .equ    COL_VALUE,      11      /* "Neden  : " den sonrasi */
        .equ    COL_REG1,       2
        .equ    COL_REG2,       21
        .equ    COL_REG3,       40
        .equ    COL_REG4,       59

        .section .bss.k_panic, "aw", %nobits
        .balign 4
        .global k_panic_info
        .global k_panic_text
k_panic_info:   .space  PI_SIZE
k_panic_text:   .space  PANIC_ROWS * GPU_COLS

/*
 * k_fault — HardFault / MemManage / BusFault / UsageFault isleyicisi
 *   Girdi   : lr = EXC_RETURN; islemcinin kaydi MSP ya da PSP'de
 *   Cikti   : donmez
 *   Bozar   : her seyi (MSP'yi basa sarar)
 */
        .section .text.k_fault, "ax", %progbits
        .global HardFault_Handler
        .global MemManage_Handler
        .global BusFault_Handler
        .global UsageFault_Handler
        .thumb_set HardFault_Handler, k_fault
        .thumb_set MemManage_Handler, k_fault
        .thumb_set BusFault_Handler, k_fault
        .thumb_set UsageFault_Handler, k_fault
        .type   k_fault, %function
        .thumb_func
k_fault:
        cpsid   i
        ldr     r0, =k_panic_info
        add     r1, r0, #PI_R4
        stmia   r1, {r4-r11}            /* islemcinin kaydetmedigi yazmaclar hala yerinde */
        mov     r5, r0                  /* r5 = k_panic_info (dosya boyunca) */
        mov     r6, lr                  /* r6 = EXC_RETURN */
        str     r6, [r5, #PI_EXC_RETURN]
        tst     r6, #EXC_RETURN_PSP_BIT
        ite     eq
        mrseq   r4, msp
        mrsne   r4, psp                 /* r4 = islemcinin kaydinin adresi */

        /* kayit gecerli bir bellekte mi (yigin isaretcisinin kendisi bozuk olabilir) */
        mov     r0, r4
        movs    r1, #HW_FRAME_BYTES
        movs    r2, #0
        bl      k_user_range_ok         /* yigin kullanmaz */
        str     r0, [r5, #PI_FRAME_OK]
        mov     r7, r4                  /* r7 = hatadan onceki SP (kayit okunamazsa: adresi) */
        cbz     r0, 2f
        movs    r1, #0
1:      ldr     r2, [r4, r1]
        str     r2, [r5, r1]            /* PI_R0.. = kaydin 8 sozcugu */
        adds    r1, r1, #4
        cmp     r1, #HW_FRAME_BYTES
        blo     1b
        add     r7, r4, #HW_FRAME_BYTES
        tst     r6, #EXC_RETURN_NO_FPU_BIT
        it      eq
        addeq   r7, r7, #FPU_FRAME_BYTES
        ldr     r2, [r5, #PI_XPSR]
        tst     r2, #XPSR_STKALIGN
        it      ne
        addne   r7, r7, #4
2:      str     r7, [r5, #PI_SP]

        /* kayit kopyalandi: MSP'yi basa sar ki buradan sonrasi saglam bir yiginda calissin */
        ldr     r0, =_estack
        msr     msp, r0

        ldr     r0, =SCB_CFSR
        ldr     r1, [r0]
        str     r1, [r5, #PI_CFSR]
        ldr     r0, =SCB_HFSR
        ldr     r1, [r0]
        str     r1, [r5, #PI_HFSR]
        ldr     r0, =SCB_MMFAR
        ldr     r1, [r0]
        str     r1, [r5, #PI_MMFAR]
        ldr     r0, =SCB_BFAR
        ldr     r1, [r0]
        str     r1, [r5, #PI_BFAR]
        mrs     r1, control
        str     r1, [r5, #PI_CONTROL]
        mrs     r1, ipsr
        str     r1, [r5, #PI_EXC_NO]

        movs    r1, #PANIC_NO_TASK
        ldr     r0, =k_started
        ldr     r0, [r0]
        cbz     r0, 3f
        ldr     r0, =k_current
        ldr     r0, [r0]
        cbz     r0, 3f
        ldrb    r1, [r0, #TCB_ID]
3:      str     r1, [r5, #PI_TASK]

        bl      k_leds_all_on           /* monitor olmasa da gorunsun; SPI'dan once */
        bl      panic_build
        bl      panic_show
        movs    r0, #1
        str     r0, [r5, #PI_DONE]
4:      b       4b                      /* kesmeler kapali: yalnizca RESET cikarir */
        .size   k_fault, . - k_fault
        .ltorg

/*
 * pt_goto — (dosya ici) yazma yerini k_panic_text'te (satir, sutun)'a tasir
 *   Girdi: r0 = satir, r1 = sutun. Cikti: r8 = yazma adresi. Bozar: r0, r2.
 */
        .section .text.panic_text, "ax", %progbits
        .type   pt_goto, %function
        .thumb_func
pt_goto:
        movs    r2, #GPU_COLS
        mla     r0, r0, r2, r1
        ldr     r2, =k_panic_text
        add     r8, r2, r0
        bx      lr
        .size   pt_goto, . - pt_goto

/*
 * pt_puts — (dosya ici) 0 ile biten yaziyi yazma yerine ekler (en fazla PT_MAX karakter)
 *   Girdi: r0 = yazi, r8 = yazma adresi. Cikti: r8 ilerler. Bozar: r0-r2.
 */
        .type   pt_puts, %function
        .thumb_func
pt_puts:
        movs    r2, #PT_MAX
1:      ldrb    r1, [r0], #1
        cbz     r1, 2f
        strb    r1, [r8], #1
        subs    r2, r2, #1
        bne     1b
2:      bx      lr
        .size   pt_puts, . - pt_puts

/*
 * pt_hex — (dosya ici) 32 bitlik degeri 8 onaltilik basamak olarak ekler
 *   Girdi: r0 = deger, r8 = yazma adresi. Cikti: r8 ilerler. Bozar: r0-r2.
 */
        .type   pt_hex, %function
        .thumb_func
pt_hex:
        movs    r1, #8
1:      lsrs    r2, r0, #28             /* en ustteki 4 bit */
        lsls    r0, r0, #4
        cmp     r2, #10
        ite     lo
        addlo   r2, r2, #'0'
        addhs   r2, r2, #('A' - 10)
        strb    r2, [r8], #1
        subs    r1, r1, #1
        bne     1b
        bx      lr
        .size   pt_hex, . - pt_hex
        .ltorg

/*
 * panic_build — (dosya ici) dokumu k_panic_text'e yazar
 *   Girdi   : r5 = k_panic_info (dolu)
 *   Bozar   : r0-r3, r8, r12
 */
        .section .text.panic_build, "ax", %progbits
        .type   panic_build, %function
        .thumb_func
panic_build:
        push    {r4, r6, r7, lr}

        ldr     r0, =k_panic_text       /* hepsi bosluk */
        ldr     r1, =(PANIC_ROWS * GPU_COLS)
        movs    r2, #' '
1:      strb    r2, [r0], #1
        subs    r1, r1, #1
        bne     1b

        /* sabit yazilar */
        ldr     r4, =panic_fixed
2:      ldr     r2, [r4, #4]
        cbz     r2, 3f
        ldrb    r0, [r4, #0]
        ldrb    r1, [r4, #1]
        bl      pt_goto
        ldr     r0, [r4, #4]
        bl      pt_puts
        adds    r4, r4, #8
        b       2b

        /* yazmaclar: etiket + deger */
3:      ldr     r4, =panic_regs
4:      ldr     r2, [r4, #4]
        cbz     r2, 5f
        ldrb    r0, [r4, #0]
        ldrb    r1, [r4, #1]
        bl      pt_goto
        ldr     r0, [r4, #4]
        bl      pt_puts
        ldrb    r0, [r4, #2]
        ldr     r0, [r5, r0]
        bl      pt_hex
        adds    r4, r4, #8
        b       4b

        /* neden: CFSR'de kurulu ilk bilinen bit */
5:      movs    r0, #ROW_REASON
        movs    r1, #COL_VALUE
        bl      pt_goto
        ldr     r1, [r5, #PI_CFSR]
        ldr     r4, =panic_reasons
6:      ldr     r2, [r4, #0]
        cbz     r2, 7f                  /* tablo bitti: "bilinmiyor" */
        tst     r1, r2
        bne     7f
        adds    r4, r4, #8
        b       6b
7:      ldr     r0, [r4, #4]
        bl      pt_puts

        /* gorev: numara + ad */
        movs    r0, #ROW_TASK
        movs    r1, #COL_VALUE
        bl      pt_goto
        ldr     r4, [r5, #PI_TASK]
        cmp     r4, #PANIC_NO_TASK
        bne     8f
        ldr     r0, =s_no_task
        bl      pt_puts
        b       10f
8:      add     r0, r4, #'0'
        strb    r0, [r8], #1
        movs    r0, #' '
        strb    r0, [r8], #1
        ldr     r0, =k_tasks
        add     r0, r0, r4, lsl #5      /* TCB_SIZE = 32 */
        ldr     r6, [r0, #TCB_NAME]
        mov     r0, r6                  /* ad isaretcisi bozulmus olabilir */
        movs    r1, #NAME_CHECK_BYTES
        movs    r2, #0
        bl      k_user_range_ok
        cbz     r0, 9f
        mov     r0, r6
        bl      pt_puts
9:      ldr     r0, [r5, #PI_EXC_RETURN]
        tst     r0, #EXC_RETURN_THREAD_BIT
        bne     10f
        ldr     r0, =s_in_handler
        bl      pt_puts

        /* aciklama satiri: kayit okunamadiysa uyari */
10:     movs    r0, #ROW_NOTE
        movs    r1, #COL_LEFT
        bl      pt_goto
        ldr     r0, [r5, #PI_FRAME_OK]
        cmp     r0, #0
        ite     ne
        ldrne   r0, =s_note_pc
        ldreq   r0, =s_note_bad
        bl      pt_puts
        pop     {r4, r6, r7, pc}
        .size   panic_build, . - panic_build
        .ltorg

/*
 * panic_show — (dosya ici) k_panic_text'i ekrana gonderir
 *   Yarida kalmis bir SPI cercevesini kapatir, ekrani maviye boyar, imleci
 *   gizler, satirlari yazar. Bozar: r0-r3, r12.
 */
        .section .text.panic_show, "ax", %progbits
        .type   panic_show, %function
        .thumb_func
panic_show:
        push    {r4, r6, r7, lr}
        bl      spi2_deselect           /* baska bir gorev cercevenin ortasinda kesilmis olabilir */
        ldr     r0, =SPI2_BASE
        ldr     r1, [r0, #SPI_DR]       /* okunmamis bayti ve tasma bayragini temizle */
        ldr     r1, [r0, #SPI_SR]       /* (RM0090 28.4.8: OVR, DR sonra SR okunarak silinir) */

        movs    r0, #GFX_MODE_TEXT      /* grafik modunda (cube) olabiliriz: metne don */
        bl      gfx_mode_impl
        movs    r0, #PANIC_ATTR
        bl      gpu_clear_impl
        movs    r0, #0
        movs    r1, #0
        movs    r2, #GPU_CURSOR_HIDDEN
        bl      gpu_cursor_impl

        movs    r4, #0                  /* r4 = satir */
        ldr     r6, =k_panic_text
1:      sub     sp, sp, #8
        movs    r0, #GPU_COLS
        str     r0, [sp, #0]            /* 5. arguman: uzunluk */
        movs    r0, #0
        add     r1, r4, #PANIC_TOP_ROW
        cmp     r4, #ROW_TITLE
        ite     eq
        moveq   r2, #PANIC_TITLE_ATTR
        movne   r2, #PANIC_ATTR
        mov     r3, r6
        bl      gpu_write_impl
        add     sp, sp, #8
        adds    r6, r6, #GPU_COLS
        adds    r4, r4, #1
        cmp     r4, #PANIC_ROWS
        blo     1b
        pop     {r4, r6, r7, pc}
        .size   panic_show, . - panic_show
        .ltorg

/* ------------------------------------------------------------------------ */
        .section .rodata.panic, "a", %progbits

s_title:        .asciz  "  *** TermOS PANIK ***   Islemci bir hata yakaladi; sistem durduruldu."
s_reason:       .asciz  "Neden  :"
s_task:         .asciz  "Gorev  :"
s_reset:        .asciz  "Yeniden baslatmak icin karttaki siyah RESET dugmesine basin."
s_note2:        .asciz  "CFSR: hatanin turu. BFAR: erisilemeyen adres (PRECISERR varsa gecerli)."
s_note_pc:      .asciz  "PC: hataya yol acan komutun adresi (build/termos.lst dosyasinda aranir)."
s_note_bad:     .asciz  "UYARI: yigin isaretcisi gecersiz; R0-R3, R12, LR, PC, xPSR okunamadi (0)."
s_no_task:      .asciz  "yok (cekirdek baslamadan once)"
s_in_handler:   .asciz  "  (hata bir kesme isleyicisinin icinde)"

l_r0:   .asciz  "R0   = "
l_r1:   .asciz  "R1   = "
l_r2:   .asciz  "R2   = "
l_r3:   .asciz  "R3   = "
l_r4:   .asciz  "R4   = "
l_r5:   .asciz  "R5   = "
l_r6:   .asciz  "R6   = "
l_r7:   .asciz  "R7   = "
l_r8:   .asciz  "R8   = "
l_r9:   .asciz  "R9   = "
l_r10:  .asciz  "R10  = "
l_r11:  .asciz  "R11  = "
l_r12:  .asciz  "R12  = "
l_sp:   .asciz  "SP   = "
l_lr:   .asciz  "LR   = "
l_pc:   .asciz  "PC   = "
l_xpsr: .asciz  "xPSR = "
l_cfsr: .asciz  "CFSR = "
l_hfsr: .asciz  "HFSR = "
l_bfar: .asciz  "BFAR = "
l_mmfar: .asciz "MMFAR= "
l_excr: .asciz  "EXC_RETURN = "

r_undef:    .asciz  "tanimsiz komut (UNDEFINSTR)"
r_invstate: .asciz  "Thumb olmayan koda dallanma (INVSTATE)"
r_invpc:    .asciz  "gecersiz istisna donusu (INVPC)"
r_nocp:     .asciz  "FPU kapaliyken FPU komutu (NOCP)"
r_unalign:  .asciz  "hizasiz bellek erisimi (UNALIGNED)"
r_divzero:  .asciz  "sifira bolme (DIVBYZERO)"
r_precise:  .asciz  "gecersiz adrese erisim (PRECISERR); adres BFAR'da"
r_imprecise: .asciz "gecersiz adrese yazma, yeri kesin degil (IMPRECISERR)"
r_ibus:     .asciz  "gecersiz adresten komut okuma (IBUSERR)"
r_stk:      .asciz  "istisna girisinde yigina yazilamadi (STKERR): yigin tasmasi?"
r_unstk:    .asciz  "istisna donusunde yigin okunamadi (UNSTKERR)"
r_iacc:     .asciz  "calistirilamayan adresten komut (IACCVIOL)"
r_dacc:     .asciz  "veri erisim ihlali (DACCVIOL)"
r_unknown:  .asciz  "bilinmiyor (CFSR'de tanidik bit yok)"

        .balign 4
        .macro  FIXED row, col, sym
        .byte   \row, \col, 0, 0
        .word   \sym
        .endm
        .macro  REG row, col, off, sym
        .byte   \row, \col, \off, 0
        .word   \sym
        .endm

panic_fixed:
        FIXED   ROW_TITLE,  0,        s_title
        FIXED   ROW_REASON, COL_LEFT, s_reason
        FIXED   ROW_TASK,   COL_LEFT, s_task
        FIXED   ROW_NOTE2,  COL_LEFT, s_note2
        FIXED   ROW_RESET,  COL_LEFT, s_reset
        .word   0, 0

panic_regs:
        REG     (ROW_REGS + 0), COL_REG1, PI_R0,  l_r0
        REG     (ROW_REGS + 0), COL_REG2, PI_R1,  l_r1
        REG     (ROW_REGS + 0), COL_REG3, PI_R2,  l_r2
        REG     (ROW_REGS + 0), COL_REG4, PI_R3,  l_r3
        REG     (ROW_REGS + 1), COL_REG1, (PI_R4 + 0),  l_r4
        REG     (ROW_REGS + 1), COL_REG2, (PI_R4 + 4),  l_r5
        REG     (ROW_REGS + 1), COL_REG3, (PI_R4 + 8),  l_r6
        REG     (ROW_REGS + 1), COL_REG4, (PI_R4 + 12), l_r7
        REG     (ROW_REGS + 2), COL_REG1, (PI_R4 + 16), l_r8
        REG     (ROW_REGS + 2), COL_REG2, (PI_R4 + 20), l_r9
        REG     (ROW_REGS + 2), COL_REG3, (PI_R4 + 24), l_r10
        REG     (ROW_REGS + 2), COL_REG4, (PI_R4 + 28), l_r11
        REG     (ROW_REGS + 3), COL_REG1, PI_R12, l_r12
        REG     (ROW_REGS + 3), COL_REG2, PI_SP,  l_sp
        REG     (ROW_REGS + 3), COL_REG3, PI_LR,  l_lr
        REG     (ROW_REGS + 3), COL_REG4, PI_PC,  l_pc
        REG     (ROW_REGS + 4), COL_REG1, PI_XPSR, l_xpsr
        REG     (ROW_REGS + 4), COL_REG2, PI_CFSR, l_cfsr
        REG     (ROW_REGS + 4), COL_REG3, PI_HFSR, l_hfsr
        REG     (ROW_REGS + 5), COL_REG1, PI_BFAR, l_bfar
        REG     (ROW_REGS + 5), COL_REG2, PI_MMFAR, l_mmfar
        REG     (ROW_REGS + 5), COL_REG3, PI_EXC_RETURN, l_excr
        .word   0, 0

/* CFSR biti -> aciklama; ilk eslesen yazilir. Son satir (maske 0) varsayilandir. */
panic_reasons:
        .word   SCB_CFSR_UNDEFINSTR,  r_undef
        .word   SCB_CFSR_INVSTATE,    r_invstate
        .word   SCB_CFSR_INVPC,       r_invpc
        .word   SCB_CFSR_NOCP,        r_nocp
        .word   SCB_CFSR_UNALIGNED,   r_unalign
        .word   SCB_CFSR_DIVBYZERO,   r_divzero
        .word   SCB_CFSR_PRECISERR,   r_precise
        .word   SCB_CFSR_IMPRECISERR, r_imprecise
        .word   SCB_CFSR_IBUSERR,     r_ibus
        .word   SCB_CFSR_STKERR,      r_stk
        .word   SCB_CFSR_UNSTKERR,    r_unstk
        .word   SCB_CFSR_IACCVIOL,    r_iacc
        .word   SCB_CFSR_DACCVIOL,    r_dacc
        .word   0,                    r_unknown
