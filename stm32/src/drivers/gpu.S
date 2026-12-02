/*
 * gpu.S — FPGA metin GPU'su surucusu (SPI komutlari, CLAUDE.md bolum 3)
 *
 * Her fonksiyon bir komutu tek NSS cercevesinde gonderir:
 *     NSS dusuk -> [opcode][argumanlar...] -> NSS yuksek
 *
 * CLEAR, SCROLL ve FILL_RECT'i FPGA arka planda (saat basina 1 hucre) yapar;
 * bu surede yeni doldurma komutlarini yok sayar. Bu yuzden bu uc fonksiyon
 * komuttan sonra gpu_wait_ready ile mesgul bitinin inmesini bekler.
 *
 * Kilit (Asama 5): disariya acik her fonksiyon, komutu gpu_mutex'i tutarak
 * gonderir; boylece iki gorevin SPI baytlari birbirine karismaz ve bir
 * doldurma komutu bitmeden baska gorev yazamaz. Dosyadaki *_impl
 * fonksiyonlari kilitsiz govdelerdir; disaridan cagrilmaz. En altta her biri
 * icin kilitli sarmalayici uretilir. os_init'ten SONRA cagrilmalidir.
 */

#include "stm32f407_regs.inc"
#include "kernel_layout.h"

        .syntax unified
        .cpu    cortex-m4
        .thumb

/*
 * gpu_tx — (dosya ici) bir tamponu SPI'dan gonderir; NSS'ye dokunmaz
 *   Girdi   : r0 = tampon adresi, r1 = bayt sayisi (0 olabilir)
 *   Bozar   : r0-r3
 */
        .section .text.gpu_tx, "ax", %progbits
        .type   gpu_tx, %function
        .thumb_func
gpu_tx:
        push    {r4, r5, r6, lr}
        mov     r4, r0
        mov     r5, r1
1:      cbz     r5, 2f
        ldrb    r0, [r4], #1
        bl      spi2_xfer
        subs    r5, r5, #1
        b       1b
2:      pop     {r4, r5, r6, pc}
        .size   gpu_tx, . - gpu_tx

/*
 * gpu_send — (dosya ici) bir komutu kendi cercevesinde gonderir
 *   Girdi   : r0 = tampon adresi, r1 = bayt sayisi
 *   Bozar   : r0-r3
 */
        .section .text.gpu_send, "ax", %progbits
        .type   gpu_send, %function
        .thumb_func
gpu_send:
        push    {r4, r5, r6, lr}
        mov     r4, r0
        mov     r5, r1
        bl      spi2_select
        mov     r0, r4
        mov     r1, r5
        bl      gpu_tx
        bl      spi2_deselect
        pop     {r4, r5, r6, pc}
        .size   gpu_send, . - gpu_send

/*
 * void gpu_init(uint32_t br)
 *   SPI2'yi verilen hizla kurar.
 *   Girdi: r0 = SPI hiz kodu (SPI_BR_DIV*). Bozar: r0-r3, r12. Kesme: guvenli degil.
 */
        .section .text.gpu_init, "ax", %progbits
        .global gpu_init
        .type   gpu_init, %function
        .thumb_func
gpu_init:
        b       spi2_init
        .size   gpu_init, . - gpu_init

/*
 * uint8_t gpu_status(void)
 *   STATUS komutunu gonderir; cevap bir sonraki baytta gelir.
 *   Cikti   : r0 = durum bayti (bit 7 mesgul, bit 6-0 = 0x54)
 *   Bozar   : r1-r3
 *   Kesme   : guvenli degil
 */
        .section .text.gpu_status_impl, "ax", %progbits
        .type   gpu_status_impl, %function
        .thumb_func
gpu_status_impl:
        push    {r4, lr}
        bl      spi2_select
        movs    r0, #GPU_OP_STATUS
        bl      spi2_xfer               /* bu baytta gelen: tus bayti (atilir) */
        movs    r0, #GPU_OP_NOP
        bl      spi2_xfer               /* bu baytta gelen: durum */
        mov     r4, r0
        bl      spi2_deselect
        mov     r0, r4
        pop     {r4, pc}
        .size   gpu_status_impl, . - gpu_status_impl

/*
 * int gpu_wait_ready(void)
 *   Durum 0x54 (bosta) olana kadar STATUS sorar.
 *   Cikti   : r0 = 0 hazir; -1 GPU_READY_TRIES denemede hazir olmadi
 *             (FPGA cevap vermiyor ya da MISO hatti bagli degil)
 *   Bozar   : r1-r3
 *   Kesme   : guvenli degil
 */
        .section .text.gpu_wait_ready_impl, "ax", %progbits
        .type   gpu_wait_ready_impl, %function
        .thumb_func
gpu_wait_ready_impl:
        push    {r4, lr}
        ldr     r4, =GPU_READY_TRIES
1:      bl      gpu_status_impl
        cmp     r0, #GPU_STATUS_IDLE
        beq     2f
        subs    r4, r4, #1
        bne     1b
        ldr     r1, =gpu_error_count    /* cevap gelmedi: say */
        ldr     r0, [r1]
        adds    r0, r0, #1
        str     r0, [r1]
        mvn     r0, #0                  /* -1 */
        pop     {r4, pc}
2:      movs    r0, #0
        pop     {r4, pc}
        .size   gpu_wait_ready_impl, . - gpu_wait_ready_impl
        .ltorg

/*
 * int gpu_clear(uint8_t attr)
 *   Tum ekrani bosluk + attr ile doldurur, scroll ofsetini sifirlar.
 *   Girdi   : r0 = renk (attr)
 *   Cikti   : r0 = gpu_wait_ready sonucu (0 / -1)
 *   Bozar   : r1-r3
 */
        .section .text.gpu_clear_impl, "ax", %progbits
        .global gpu_clear_impl          /* kilitsiz: yalnizca kernel/panic.S */
        .type   gpu_clear_impl, %function
        .thumb_func
gpu_clear_impl:
        movs    r1, #GPU_OP_CLEAR
        b       gpu_cmd1_wait
        .size   gpu_clear_impl, . - gpu_clear_impl

/*
 * int gpu_scroll(uint8_t n)
 *   Ekrani n satir yukari kaydirir; acilan satirlar son CLEAR rengiyle temizlenir.
 *   Girdi   : r0 = satir sayisi
 *   Cikti   : r0 = gpu_wait_ready sonucu (0 / -1)
 *   Bozar   : r1-r3
 */
        .section .text.gpu_scroll_impl, "ax", %progbits
        .type   gpu_scroll_impl, %function
        .thumb_func
gpu_scroll_impl:
        movs    r1, #GPU_OP_SCROLL
        b       gpu_cmd1_wait
        .size   gpu_scroll_impl, . - gpu_scroll_impl

/*
 * gpu_cmd1_wait — (dosya ici) tek argumanli komut gonder, bitmesini bekle
 *   Girdi   : r0 = arguman, r1 = opcode
 *   Cikti   : r0 = gpu_wait_ready sonucu
 */
        .section .text.gpu_cmd1_wait, "ax", %progbits
        .type   gpu_cmd1_wait, %function
        .thumb_func
gpu_cmd1_wait:
        push    {r4, lr}
        sub     sp, sp, #8
        strb    r1, [sp, #0]
        strb    r0, [sp, #1]
        mov     r0, sp
        movs    r1, #2
        bl      gpu_send
        add     sp, sp, #8
        bl      gpu_wait_ready_impl
        pop     {r4, pc}
        .size   gpu_cmd1_wait, . - gpu_cmd1_wait

/*
 * int gpu_fill_rect(uint8_t x, uint8_t y, uint8_t w, uint8_t h, uint8_t ch, uint8_t attr)
 *   Girdi   : r0 = x, r1 = y, r2 = w, r3 = h, [sp] = ch, [sp + 4] = attr
 *   Cikti   : r0 = gpu_wait_ready sonucu (0 / -1)
 *   Bozar   : r1-r3
 */
        .section .text.gpu_fill_rect_impl, "ax", %progbits
        .type   gpu_fill_rect_impl, %function
        .thumb_func
gpu_fill_rect_impl:
        push    {r4, r5, r6, lr}        /* 16 bayt: yigindaki argumanlar sp + 16'da */
        ldr     r4, [sp, #16]           /* ch */
        ldr     r5, [sp, #20]           /* attr */
        sub     sp, sp, #8
        movs    r6, #GPU_OP_FILL_RECT
        strb    r6, [sp, #0]
        strb    r0, [sp, #1]
        strb    r1, [sp, #2]
        strb    r2, [sp, #3]
        strb    r3, [sp, #4]
        strb    r4, [sp, #5]
        strb    r5, [sp, #6]
        mov     r0, sp
        movs    r1, #7
        bl      gpu_send
        add     sp, sp, #8
        bl      gpu_wait_ready_impl
        pop     {r4, r5, r6, pc}
        .size   gpu_fill_rect_impl, . - gpu_fill_rect_impl

/*
 * void gpu_putc_at(uint8_t x, uint8_t y, uint8_t ch, uint8_t attr)
 *   Girdi   : r0 = x, r1 = y, r2 = karakter, r3 = renk
 *   Bozar   : r0-r3
 */
        .section .text.gpu_putc_at_impl, "ax", %progbits
        .type   gpu_putc_at_impl, %function
        .thumb_func
gpu_putc_at_impl:
        push    {r4, lr}
        sub     sp, sp, #8
        movs    r4, #GPU_OP_PUTC_AT
        strb    r4, [sp, #0]
        strb    r0, [sp, #1]
        strb    r1, [sp, #2]
        strb    r2, [sp, #3]
        strb    r3, [sp, #4]
        mov     r0, sp
        movs    r1, #5
        bl      gpu_send
        add     sp, sp, #8
        pop     {r4, pc}
        .size   gpu_putc_at_impl, . - gpu_putc_at_impl

/*
 * void gpu_cursor(uint8_t x, uint8_t y, uint8_t mode)
 *   Girdi   : r0 = x, r1 = y, r2 = GPU_CURSOR_HIDDEN / STEADY / BLINK
 *   Bozar   : r0-r3
 */
        .section .text.gpu_cursor_impl, "ax", %progbits
        .global gpu_cursor_impl         /* kilitsiz: yalnizca kernel/panic.S */
        .type   gpu_cursor_impl, %function
        .thumb_func
gpu_cursor_impl:
        push    {r4, lr}
        sub     sp, sp, #8
        movs    r4, #GPU_OP_CURSOR
        strb    r4, [sp, #0]
        strb    r0, [sp, #1]
        strb    r1, [sp, #2]
        strb    r2, [sp, #3]
        mov     r0, sp
        movs    r1, #4
        bl      gpu_send
        add     sp, sp, #8
        pop     {r4, pc}
        .size   gpu_cursor_impl, . - gpu_cursor_impl

/*
 * void gpu_write(uint8_t x, uint8_t y, uint8_t attr, const char *buf, uint32_t len)
 *   (x, y)'den baslayarak len karakter yazar; satir sonunda FPGA kirpar.
 *   Girdi   : r0 = x, r1 = y, r2 = renk, r3 = tampon, [sp] = uzunluk
 *             (80'den buyukse 80'e indirilir: protokol siniri)
 *   Bozar   : r0-r3
 */
        .section .text.gpu_write_impl, "ax", %progbits
        .global gpu_write_impl          /* kilitsiz: yalnizca kernel/panic.S */
        .type   gpu_write_impl, %function
        .thumb_func
gpu_write_impl:
        push    {r4, r5, r6, lr}        /* 16 bayt: yigindaki arguman sp + 16'da */
        ldr     r5, [sp, #16]           /* len */
        mov     r4, r3                  /* buf */
        cmp     r5, #GPU_COLS
        it      hi
        movhi   r5, #GPU_COLS
        sub     sp, sp, #8
        movs    r6, #GPU_OP_WRITE
        strb    r6, [sp, #0]
        strb    r0, [sp, #1]
        strb    r1, [sp, #2]
        strb    r2, [sp, #3]
        strb    r5, [sp, #4]
        bl      spi2_select
        mov     r0, sp
        movs    r1, #5
        bl      gpu_tx                  /* baslik */
        mov     r0, r4
        mov     r1, r5
        bl      gpu_tx                  /* karakterler, ayni cercevede */
        bl      spi2_deselect
        add     sp, sp, #8
        pop     {r4, r5, r6, pc}
        .size   gpu_write_impl, . - gpu_write_impl

/*
 * void gpu_puts(uint8_t x, uint8_t y, uint8_t attr, const char *str)
 *   Sonu 0 ile biten yaziyi yazar (en fazla 80 karakter).
 *   Girdi   : r0 = x, r1 = y, r2 = renk, r3 = yazi
 *   Bozar   : r0-r3, r12
 */
        .section .text.gpu_puts_impl, "ax", %progbits
        .type   gpu_puts_impl, %function
        .thumb_func
gpu_puts_impl:
        push    {r4, lr}
        sub     sp, sp, #8
        movs    r4, #0                  /* uzunluk */
1:      ldrb    r12, [r3, r4]
        cmp     r12, #0
        beq     2f
        adds    r4, r4, #1
        cmp     r4, #GPU_COLS
        blo     1b
2:      str     r4, [sp, #0]            /* 5. arguman: len */
        bl      gpu_write_impl
        add     sp, sp, #8
        pop     {r4, pc}
        .size   gpu_puts_impl, . - gpu_puts_impl

/*
 * uint8_t gpu_read_key(void)
 *   Tek baytlik NOP cercevesi gonderir. FPGA'nin tus FIFO'su bos degilse
 *   bastaki scancode ayni baytta MISO'dan gelir ve FIFO bir ilerler (bir tusu
 *   tuketmenin tek yolu budur; diger komutlar FIFO'ya dokunmaz).
 *   Cikti   : r0 = scancode; FIFO bossa 0
 *   Bozar   : r1-r3
 */
        .section .text.gpu_read_key_impl, "ax", %progbits
        .type   gpu_read_key_impl, %function
        .thumb_func
gpu_read_key_impl:
        push    {r4, lr}
        bl      spi2_select
        movs    r0, #GPU_OP_NOP
        bl      spi2_xfer
        mov     r4, r0
        bl      spi2_deselect
        mov     r0, r4
        pop     {r4, pc}
        .size   gpu_read_key_impl, . - gpu_read_key_impl

/* ======================================================================== */
/* Veri                                                                     */
/* ======================================================================== */
        .section .bss.gpu_data, "aw", %nobits
        .balign 4
        .global gpu_error_count
        .global gpu_mutex               /* drivers/gfx.S de ayni kilidi kullanir */
gpu_mutex:       .space 4       /* os_mutex_t */
gpu_error_count: .space 4       /* gpu_wait_ready kac kez zaman asimina ugradi */

/* ======================================================================== */
/* Kilitli sarmalayicilar                                                   */
/*                                                                          */
/* gpu_locked ad, yigin_argumani_var_mi                                     */
/*   r0-r3 argumanlarini korur, gpu_mutex'i alir, ad_impl'i cagirir,        */
/*   sonucu (r0) koruyarak kilidi birakir. Yigindan arguman alan            */
/*   fonksiyonlarda (5. ve 6. arguman) o iki sozcuk yeni yigin tepesine     */
/*   kopyalanir ki govde onlari yine [sp]'de bulsun.                        */
/*   Bozar: r1-r3, r12. Kesme: yalnizca gorevden / acilistan cagrilir.      */
/* ======================================================================== */
        .macro  gpu_locked name, stackargs
        .section .text.\name, "ax", %progbits
        .global \name
        .type   \name, %function
        .thumb_func
\name:
        push    {r4, r5, r6, r7, r8, lr}        /* 24 bayt */
        mov     r4, r0
        mov     r5, r1
        mov     r6, r2
        mov     r7, r3
        ldr     r0, =gpu_mutex
        bl      os_mutex_lock
        .if     \stackargs
        ldr     r0, [sp, #24]
        ldr     r1, [sp, #28]
        sub     sp, sp, #8
        str     r0, [sp, #0]
        str     r1, [sp, #4]
        .endif
        mov     r0, r4
        mov     r1, r5
        mov     r2, r6
        mov     r3, r7
        bl      \name\()_impl
        .if     \stackargs
        add     sp, sp, #8
        .endif
        mov     r4, r0
        ldr     r0, =gpu_mutex
        bl      os_mutex_unlock
        mov     r0, r4
        pop     {r4, r5, r6, r7, r8, pc}
        .size   \name, . - \name
        .ltorg
        .endm

        gpu_locked gpu_status, 0
        gpu_locked gpu_wait_ready, 0
        gpu_locked gpu_clear, 0
        gpu_locked gpu_scroll, 0
        gpu_locked gpu_putc_at, 0
        gpu_locked gpu_cursor, 0
        gpu_locked gpu_puts, 0
        gpu_locked gpu_read_key, 0
        gpu_locked gpu_write, 1
        gpu_locked gpu_fill_rect, 1
