/*
 * kbd.S — klavye surucusu (PS/2 scancode set 2 -> karakter, ABD duzeni)
 *
 * Yol:  klavye -> FPGA (ps2_rx, key_fifo) -> KEY_IRQ (PB11) + SPI -> burasi
 *
 *   1. FPGA'nin tus FIFO'su bos degilken KEY_IRQ = 1'dir. Yukselen kenar
 *      EXTI11 kesmesini uretir.
 *   2. Kesme isleyicisi SPI'ya DOKUNMAZ (SPI o an baska bir gorevin elinde
 *      olabilir); yalnizca kbd_sem semaforunu verir.
 *   3. kbd_task (yuksek oncelikli gorev) uyanir, FIFO bosalana kadar
 *      gpu_read_key ile scancode okur.
 *   4. Her scancode kbd_translate'ten gecer; karakter cikarsa kbd_queue'ya
 *      konur. Okuyan taraf kbd_getc ile alir.
 *
 * Kesme kacarsa (ornegin KEY_IRQ zaten 1 iken yeni tus geldiyse kenar
 * olusmaz) tuslar takilmasin diye gorev KBD_POLL_MS'de bir pine ayrica bakar.
 *
 * Scancode set 2 ozeti:
 *   basma    : <kod>            ornek 'A' = 1C
 *   birakma  : F0 <kod>         ornek F0 1C
 *   genisletilmis tuslar (oklar, Home, End, Delete, sag Ctrl): E0 <kod>,
 *   birakma E0 F0 <kod>
 *   Tus basili tutulursa klavye basma kodunu tekrar tekrar gonderir.
 *
 * Hata ayiklama girisi: klavye yokken PC, ST-LINK uzerinden kbd_inject kutusuna
 * cevrilmis karakter yazar (tools/termkey.py). Gorev her uyanista kutuya da bakar
 * ve bulduklarini ayni kuyruga koyar; ust katmanlar farki gormez.
 *
 * Tablolar bu dosyanin sonundadir. Ozel tuslarin kodlari (KEY_UP ...)
 * kernel_layout.h'dedir. Klavyenin Caps Lock isigi YANMAZ: FPGA klavyeye
 * komut gondermez; Caps Lock durumu burada tutulur.
 */

#include "stm32f407_regs.inc"
#include "kernel_layout.h"

        .syntax unified
        .cpu    cortex-m4
        .thumb

        /* scancode'lar */
        .equ    SC_EXT,     0xE0        /* genisletilmis tus oneki */
        .equ    SC_BREAK,   0xF0        /* birakma oneki */
        .equ    SC_LSHIFT,  0x12
        .equ    SC_RSHIFT,  0x59
        .equ    SC_CTRL,    0x14        /* sol Ctrl; sag Ctrl = E0 14 */
        .equ    SC_CAPS,    0x58
        .equ    SC_TABLE_SIZE, 0x80     /* tablolar 0x00..0x7F kodlarini kapsar */

        /* kbd_state alanlari (her biri 1 bayt) */
        .equ    ST_BREAK,     0         /* F0 goruldu: siradaki kod bir birakma */
        .equ    ST_EXT,       1         /* E0 goruldu: siradaki kod genisletilmis */
        .equ    ST_SHIFT,     2         /* bit 0 sol Shift, bit 1 sag Shift basili */
        .equ    ST_CTRL,      3         /* Ctrl basili */
        .equ    ST_CAPS,      4         /* Caps Lock acik */
        .equ    ST_CAPS_DOWN, 5         /* Caps Lock tusu basili (tekrarlari yok saymak icin) */
        .equ    ST_SIZE,      8

        .equ    KEY_IRQ_MASK, (1 << GPU_PIN_KEY_IRQ)
        .equ    EXTICR3_SHIFT, ((GPU_PIN_KEY_IRQ - 8) * 4)     /* EXTI8..11: 4'er bit */

/* ---- veri ---- */
        .section .bss.kbd_data, "aw", %nobits
        .balign 4
        .global kbd_raw_log
        .global kbd_raw_count
        .global kbd_inject
kbd_inject:     .space  KBD_INJ_SIZE            /* kbd_inject_t (drivers.h) */
kbd_sem:        .space  8                       /* os_sem_t */
kbd_queue:      .space  16                      /* os_queue_t */
kbd_queue_buf:  .space  KBD_QUEUE_LEN * 4
kbd_raw_count:  .space  4
kbd_raw_log:    .space  KBD_RAW_LOG
kbd_state:      .space  ST_SIZE

/*
 * void kbd_init(void)
 *   Semaforu ve kuyrugu kurar; PB11'i (KEY_IRQ) EXTI11'e baglar, yukselen
 *   kenar kesmesini acar. PB11'in giris olarak ayarlanmasi spi2_init'tedir.
 *   Bozar   : r0-r3, r12
 *   Kesme   : acilista bir kez, os_init ve gpu_init'ten sonra
 */
        .section .text.kbd_init, "ax", %progbits
        .global kbd_init
        .type   kbd_init, %function
        .thumb_func
kbd_init:
        push    {r4, lr}
        ldr     r0, =kbd_sem
        movs    r1, #0
        movs    r2, #1                  /* ust sinir 1: "bakilacak tus var" bayragi */
        bl      os_sem_init
        ldr     r0, =kbd_queue
        ldr     r1, =kbd_queue_buf
        movs    r2, #KBD_QUEUE_LEN
        bl      os_queue_init
        bl      kbd_reset_state

        /* SYSCFG saati, sonra EXTI11'in kaynagi = port B */
        ldr     r0, =RCC_BASE
        ldr     r1, [r0, #RCC_APB2ENR]
        orr     r1, r1, #RCC_APB2ENR_SYSCFGEN
        str     r1, [r0, #RCC_APB2ENR]
        ldr     r1, [r0, #RCC_APB2ENR]  /* saat acildiktan sonra kisa bekleme */
        ldr     r0, =SYSCFG_BASE
        ldr     r1, [r0, #SYSCFG_EXTICR3]
        bic     r1, r1, #(0xF << EXTICR3_SHIFT)
        orr     r1, r1, #(EXTI_PORT_B << EXTICR3_SHIFT)
        str     r1, [r0, #SYSCFG_EXTICR3]

        /* EXTI11: yukselen kenar, maske acik, eski bekleyeni sil */
        ldr     r0, =EXTI_BASE
        ldr     r1, [r0, #EXTI_RTSR]
        orr     r1, r1, #KEY_IRQ_MASK
        str     r1, [r0, #EXTI_RTSR]
        mov     r1, #KEY_IRQ_MASK
        str     r1, [r0, #EXTI_PR]
        ldr     r1, [r0, #EXTI_IMR]
        orr     r1, r1, #KEY_IRQ_MASK
        str     r1, [r0, #EXTI_IMR]

        /* NVIC: oncelik ve acma (IRQ 40 -> ISER1 bit 8) */
        ldr     r0, =(NVIC_IPR0 + IRQ_EXTI15_10)
        movs    r1, #KBD_IRQ_PRIO
        strb    r1, [r0]
        ldr     r0, =(NVIC_ISER0 + 4 * (IRQ_EXTI15_10 / 32))
        mov     r1, #(1 << (IRQ_EXTI15_10 % 32))
        str     r1, [r0]
        pop     {r4, pc}
        .size   kbd_init, . - kbd_init
        .ltorg

/*
 * EXTI15_10_IRQHandler — KEY_IRQ yukseldi
 *   Bekleyen kesmeyi siler ve klavye gorevini uyandirir. os_sem_post'a
 *   dogrudan dallanilir (LR'deki EXC_RETURN korunur; os_sem_post "pop {pc}"
 *   ile donunce kesmeden cikilir).
 *   Bozar: r0-r3, r12 (islemci zaten sakladi)
 */
        .section .text.EXTI15_10_IRQHandler, "ax", %progbits
        .global EXTI15_10_IRQHandler
        .type   EXTI15_10_IRQHandler, %function
        .thumb_func
EXTI15_10_IRQHandler:
        ldr     r0, =EXTI_BASE
        mov     r1, #KEY_IRQ_MASK
        str     r1, [r0, #EXTI_PR]      /* 1 yazinca silinir */
        ldr     r0, =kbd_sem
        b       os_sem_post
        .size   EXTI15_10_IRQHandler, . - EXTI15_10_IRQHandler
        .ltorg

/*
 * void kbd_task(void *arg)  — donmez
 *   Klavye gorevi: semaforu (ya da KBD_POLL_MS'yi) bekler; KEY_IRQ pini 1 ise
 *   FIFO bosalana kadar scancode okur, cevirir, karakterleri kuyruga koyar.
 *   Kuyruk doluysa karakter atilir. Bir uyanista en fazla KBD_DRAIN_MAX bayt
 *   okunur (hat arizasinda diger gorevleri ac birakmamak icin).
 *   r4 = okunan scancode, r5 = kalan okuma hakki
 */
        .section .text.kbd_task, "ax", %progbits
        .global kbd_task
        .type   kbd_task, %function
        .thumb_func
kbd_task:
1:      ldr     r0, =kbd_sem
        movs    r1, #KBD_POLL_MS
        bl      os_sem_wait             /* sonuc onemsiz: her durumda pine bakilir */
        bl      kbd_inject_poll         /* PC'den gelen karakter var mi */
        ldr     r0, =GPIOB_BASE
        ldr     r0, [r0, #GPIO_IDR]
        tst     r0, #KEY_IRQ_MASK
        beq     1b                      /* FIFO bos */
        movs    r5, #KBD_DRAIN_MAX

2:      bl      gpu_read_key
        cmp     r0, #0
        beq     1b                      /* FIFO bosaldi */
        mov     r4, r0

        /* ham kodu gunluge yaz (ekranda gostermek icin) */
        ldr     r1, =kbd_raw_count
        ldr     r2, [r1]
        and     r3, r2, #(KBD_RAW_LOG - 1)
        ldr     r0, =kbd_raw_log
        strb    r4, [r0, r3]
        adds    r2, r2, #1
        str     r2, [r1]

        mov     r0, r4
        bl      kbd_translate
        cmp     r0, #0
        beq     3f
        mov     r1, r0
        ldr     r0, =kbd_queue
        movs    r2, #OS_NO_WAIT
        bl      os_queue_send
3:      subs    r5, r5, #1
        bne     2b
        movs    r0, #1                  /* hak bitti: digerlerine yer ac, sonra devam */
        bl      os_sleep
        b       1b
        .size   kbd_task, . - kbd_task
        .ltorg

/*
 * void kbd_inject_poll(void)
 *   Hata ayiklama kutusundaki (kbd_inject) okunmamis karakterleri klavye
 *   kuyruguna tasir. 0 bayti atlanir; kuyruk doluysa karakter atilir.
 *   WR - RD kutu boyundan buyukse (PC bozuk deger yazdiysa) kutu bosaltilir.
 *   Bozar   : r0-r3, r12
 *   Kesme   : yalnizca kbd_task'tan cagrilir. PC ayni anda yazabilir: PC yalnizca
 *             WR ve BUF'a, burasi yalnizca RD'ye yazdigi icin kilit gerekmez
 *             (PC once bayti, sonra WR'yi yazar).
 *   r4 = kutunun adresi
 */
        .section .text.kbd_inject_poll, "ax", %progbits
        .global kbd_inject_poll
        .type   kbd_inject_poll, %function
        .thumb_func
kbd_inject_poll:
        push    {r4, lr}
        ldr     r4, =kbd_inject
1:      ldr     r2, [r4, #KBD_INJ_RD]
        ldr     r3, [r4, #KBD_INJ_WR]
        subs    r1, r3, r2              /* okunmamis bayt sayisi */
        beq     3f
        cmp     r1, #KBD_INJ_LEN
        bls     2f
        str     r3, [r4, #KBD_INJ_RD]   /* gecersiz: hepsini at */
        b       3f
2:      and     r3, r2, #(KBD_INJ_LEN - 1)
        add     r3, r3, r4
        ldrb    r1, [r3, #KBD_INJ_BUF]
        adds    r2, r2, #1
        str     r2, [r4, #KBD_INJ_RD]
        cmp     r1, #0
        beq     1b
        ldr     r0, =kbd_queue
        movs    r2, #OS_NO_WAIT
        bl      os_queue_send
        b       1b
3:      pop     {r4, pc}
        .size   kbd_inject_poll, . - kbd_inject_poll
        .ltorg

/*
 * int kbd_getc(uint32_t timeout_ms)
 *   Kuyruktan bir karakter alir.
 *   Girdi   : r0 = sure (OS_NO_WAIT, OS_WAIT_FOREVER ya da ms)
 *   Cikti   : r0 = karakter (1..255), sure dolduysa -1
 *   Bozar   : r1-r3, r12
 *   Kesme   : yalnizca gorevden cagrilir
 */
        .section .text.kbd_getc, "ax", %progbits
        .global kbd_getc
        .type   kbd_getc, %function
        .thumb_func
kbd_getc:
        push    {r4, lr}
        sub     sp, sp, #8
        mov     r2, r0
        ldr     r0, =kbd_queue
        mov     r1, sp
        bl      os_queue_recv
        cmp     r0, #0
        ite     eq
        ldreq   r0, [sp]
        mvnne   r0, #0
        add     sp, sp, #8
        pop     {r4, pc}
        .size   kbd_getc, . - kbd_getc
        .ltorg

/*
 * void kbd_reset_state(void)
 *   Cevirici durumunu sifirlar (Shift, Ctrl, Caps Lock, onekler).
 *   Bozar: r0-r1. Kesme: kbd_translate ile ayni anda cagrilmamali.
 */
        .section .text.kbd_reset_state, "ax", %progbits
        .global kbd_reset_state
        .type   kbd_reset_state, %function
        .thumb_func
kbd_reset_state:
        ldr     r0, =kbd_state
        movs    r1, #0
        str     r1, [r0, #0]
        str     r1, [r0, #4]
        bx      lr
        .size   kbd_reset_state, . - kbd_reset_state
        .ltorg

/*
 * uint8_t kbd_translate(uint8_t scancode)
 *   Bir scancode'u isler. Durum (onekler, Shift, Ctrl, Caps Lock) cagrilar
 *   arasinda kbd_state'te tutulur.
 *   Girdi   : r0 = scancode
 *   Cikti   : r0 = karakter; bu kod karakter uretmiyorsa (onek, birakma,
 *             Shift/Ctrl/Caps, bilinmeyen tus) 0
 *   Bozar   : r1-r3, r12
 *   Kesme   : guvenli degil; tek yerden (kbd_task) cagrilir
 *
 *   Kurallar:
 *     harf        : Shift XOR Caps Lock ise buyuk; Ctrl basiliysa kod & 0x1F
 *     diger tuslar: Shift basiliysa kbd_map_shift, degilse kbd_map_normal
 *                   (Caps Lock rakam ve isaretleri etkilemez)
 */
        .section .text.kbd_translate, "ax", %progbits
        .global kbd_translate
        .type   kbd_translate, %function
        .thumb_func
kbd_translate:
        ldr     r1, =kbd_state

        /* onekler: yalnizca bayrak kur */
        cmp     r0, #SC_BREAK
        beq     kt_set_break
        cmp     r0, #SC_EXT
        beq     kt_set_ext

        /* bayraklari al ve sifirla: r2 = birakma mi, r3 = genisletilmis mi */
        ldrb    r2, [r1, #ST_BREAK]
        ldrb    r3, [r1, #ST_EXT]
        movs    r12, #0
        strb    r12, [r1, #ST_BREAK]
        strb    r12, [r1, #ST_EXT]
        cmp     r3, #0
        bne     kt_extended

        /* --- durum tuslari --- */
        cmp     r0, #SC_LSHIFT
        beq     kt_lshift
        cmp     r0, #SC_RSHIFT
        beq     kt_rshift
        cmp     r0, #SC_CTRL
        beq     kt_ctrl
        cmp     r0, #SC_CAPS
        beq     kt_caps

        /* --- siradan tus --- */
        cmp     r2, #0
        bne     kt_none                 /* birakma: karakter yok */
        cmp     r0, #SC_TABLE_SIZE
        bhs     kt_none                 /* tablo disi kod */
        ldr     r3, =kbd_map_normal
        ldrb    r3, [r3, r0]            /* r3 = karakter (Shift'siz) */
        cmp     r3, #0
        beq     kt_none
        ldrb    r2, [r1, #ST_SHIFT]     /* r2 != 0: Shift basili */

        sub     r12, r3, #'a'
        cmp     r12, #('z' - 'a')
        bhi     kt_not_letter

        /* harf: buyuk mu = (Shift basili) XOR (Caps Lock acik) */
        cmp     r2, #0
        ite     ne
        movne   r2, #1
        moveq   r2, #0
        ldrb    r12, [r1, #ST_CAPS]
        eors    r2, r2, r12
        it      ne
        subne   r3, r3, #('a' - 'A')
        ldrb    r12, [r1, #ST_CTRL]
        cmp     r12, #0
        it      ne
        andne   r3, r3, #0x1F           /* Ctrl + harf */
        mov     r0, r3
        bx      lr

kt_not_letter:
        cmp     r2, #0
        beq     1f
        ldr     r3, =kbd_map_shift
        ldrb    r3, [r3, r0]
1:      mov     r0, r3
        bx      lr

kt_extended:
        cmp     r0, #SC_CTRL            /* E0 14 = sag Ctrl */
        beq     kt_ctrl
        cmp     r2, #0
        bne     kt_none                 /* birakma */
        ldr     r3, =kbd_map_ext        /* (scancode, karakter) ciftleri; 0 ile biter */
2:      ldrb    r12, [r3], #2
        cmp     r12, #0
        beq     kt_none                 /* listede yok (ornegin E0 12 "sahte Shift") */
        cmp     r12, r0
        bne     2b
        ldrb    r0, [r3, #-1]
        bx      lr

kt_lshift:
        movs    r12, #1
        b       kt_shift
kt_rshift:
        movs    r12, #2
kt_shift:
        ldrb    r3, [r1, #ST_SHIFT]
        cmp     r2, #0
        ite     eq
        orreq   r3, r3, r12             /* basma */
        bicne   r3, r3, r12             /* birakma */
        strb    r3, [r1, #ST_SHIFT]
        b       kt_none

kt_ctrl:
        rsb     r3, r2, #1              /* basma -> 1, birakma -> 0 */
        strb    r3, [r1, #ST_CTRL]
        b       kt_none

kt_caps:
        cmp     r2, #0
        beq     3f
        movs    r3, #0                  /* birakma */
        strb    r3, [r1, #ST_CAPS_DOWN]
        b       kt_none
3:      ldrb    r3, [r1, #ST_CAPS_DOWN]
        cmp     r3, #0
        bne     kt_none                 /* basili tutma tekrari: yok say */
        movs    r3, #1
        strb    r3, [r1, #ST_CAPS_DOWN]
        ldrb    r3, [r1, #ST_CAPS]
        eor     r3, r3, #1
        strb    r3, [r1, #ST_CAPS]
        b       kt_none

kt_set_break:
        movs    r2, #1
        strb    r2, [r1, #ST_BREAK]
        b       kt_none
kt_set_ext:
        movs    r2, #1
        strb    r2, [r1, #ST_EXT]
kt_none:
        movs    r0, #0
        bx      lr
        .size   kbd_translate, . - kbd_translate
        .ltorg

/* ======================================================================== */
/* Tablolar: scancode set 2, ABD duzeni. Indeks = scancode (0x00..0x7F).    */
/* 0 = bu kod karakter uretmez. Tus takimi (numpad) rakam olarak eslenir.   */
/* ======================================================================== */
        .section .rodata.kbd_maps, "a", %progbits

kbd_map_normal:
        .byte   0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00        /* 0x00 */
        .byte   0x00, 0x00, 0x00, 0x00, 0x00, 0x09, 0x60, 0x00        /* 0x08 */
        .byte   0x00, 0x00, 0x00, 0x00, 0x00, 0x71, 0x31, 0x00        /* 0x10 */
        .byte   0x00, 0x00, 0x7A, 0x73, 0x61, 0x77, 0x32, 0x00        /* 0x18 */
        .byte   0x00, 0x63, 0x78, 0x64, 0x65, 0x34, 0x33, 0x00        /* 0x20 */
        .byte   0x00, 0x20, 0x76, 0x66, 0x74, 0x72, 0x35, 0x00        /* 0x28 */
        .byte   0x00, 0x6E, 0x62, 0x68, 0x67, 0x79, 0x36, 0x00        /* 0x30 */
        .byte   0x00, 0x00, 0x6D, 0x6A, 0x75, 0x37, 0x38, 0x00        /* 0x38 */
        .byte   0x00, 0x2C, 0x6B, 0x69, 0x6F, 0x30, 0x39, 0x00        /* 0x40 */
        .byte   0x00, 0x2E, 0x2F, 0x6C, 0x3B, 0x70, 0x2D, 0x00        /* 0x48 */
        .byte   0x00, 0x00, 0x27, 0x00, 0x5B, 0x3D, 0x00, 0x00        /* 0x50 */
        .byte   0x00, 0x00, 0x0A, 0x5D, 0x00, 0x5C, 0x00, 0x00        /* 0x58 */
        .byte   0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x08, 0x00        /* 0x60 */
        .byte   0x00, 0x31, 0x00, 0x34, 0x37, 0x00, 0x00, 0x00        /* 0x68 */
        .byte   0x30, 0x2E, 0x32, 0x35, 0x36, 0x38, 0x1B, 0x00        /* 0x70 */
        .byte   0x00, 0x2B, 0x33, 0x2D, 0x2A, 0x39, 0x00, 0x00        /* 0x78 */

kbd_map_shift:
        .byte   0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00        /* 0x00 */
        .byte   0x00, 0x00, 0x00, 0x00, 0x00, 0x09, 0x7E, 0x00        /* 0x08 */
        .byte   0x00, 0x00, 0x00, 0x00, 0x00, 0x71, 0x21, 0x00        /* 0x10 */
        .byte   0x00, 0x00, 0x7A, 0x73, 0x61, 0x77, 0x40, 0x00        /* 0x18 */
        .byte   0x00, 0x63, 0x78, 0x64, 0x65, 0x24, 0x23, 0x00        /* 0x20 */
        .byte   0x00, 0x20, 0x76, 0x66, 0x74, 0x72, 0x25, 0x00        /* 0x28 */
        .byte   0x00, 0x6E, 0x62, 0x68, 0x67, 0x79, 0x5E, 0x00        /* 0x30 */
        .byte   0x00, 0x00, 0x6D, 0x6A, 0x75, 0x26, 0x2A, 0x00        /* 0x38 */
        .byte   0x00, 0x3C, 0x6B, 0x69, 0x6F, 0x29, 0x28, 0x00        /* 0x40 */
        .byte   0x00, 0x3E, 0x3F, 0x6C, 0x3A, 0x70, 0x5F, 0x00        /* 0x48 */
        .byte   0x00, 0x00, 0x22, 0x00, 0x7B, 0x2B, 0x00, 0x00        /* 0x50 */
        .byte   0x00, 0x00, 0x0A, 0x7D, 0x00, 0x7C, 0x00, 0x00        /* 0x58 */
        .byte   0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x08, 0x00        /* 0x60 */
        .byte   0x00, 0x31, 0x00, 0x34, 0x37, 0x00, 0x00, 0x00        /* 0x68 */
        .byte   0x30, 0x2E, 0x32, 0x35, 0x36, 0x38, 0x1B, 0x00        /* 0x70 */
        .byte   0x00, 0x2B, 0x33, 0x2D, 0x2A, 0x39, 0x00, 0x00        /* 0x78 */

/* Genisletilmis (E0 onekli) tuslar: scancode, karakter */
kbd_map_ext:
        .byte   0x75, KEY_UP
        .byte   0x72, KEY_DOWN
        .byte   0x6B, KEY_LEFT
        .byte   0x74, KEY_RIGHT
        .byte   0x6C, KEY_HOME
        .byte   0x69, KEY_END
        .byte   0x71, KEY_DELETE
        .byte   0x7D, KEY_PGUP
        .byte   0x7A, KEY_PGDN
        .byte   0x5A, KEY_ENTER         /* tus takimi Enter */
        .byte   0x4A, '/'               /* tus takimi / */
        .byte   0x00
