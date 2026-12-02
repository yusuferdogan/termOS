/*
 * gfx.S — FPGA grafik katmani surucusu (SPI komutlari 0x10-0x15, CLAUDE.md bolum 3)
 *
 * Grafik komutlari (GFX_CLEAR, LINE, TRI, SWAP) FPGA'da 256 baytlik bir komut
 * FIFO'suna girer ve rasterizer tarafindan sirayla islenir. Bu surucu yalnizca
 * bayt tasir:
 *   gfx_send    hazir komut baytlarini tek NSS cercevesinde gonderir
 *   gfx_status  GFX_STATUS sorar (FIFO dolulugu, bekleyen SWAP, rasterizer)
 * Komutlarin gecerliligini denetlemek ve FIFO'yu tasirmamak ust katmanin
 * (vfs/gfxdev.c) isidir.
 *
 * Metin surucusuyle (gpu.S) AYNI SPI hattini ve AYNI kilidi (gpu_mutex)
 * kullanir; boylece bir gorevin grafik baytlari ile baska bir gorevin metin
 * komutu birbirine karismaz. os_init'ten sonra, gorevden cagrilir.
 */

#include "stm32f407_regs.inc"
#include "kernel_layout.h"

        .syntax unified
        .cpu    cortex-m4
        .thumb

/*
 * uint8_t gfx_status(void)
 *   GFX_STATUS komutunu gonderir; cevap bir sonraki baytta gelir (o bayt NOP
 *   olarak gonderilir; cevap tus olmadigi icin tus FIFO'su ilerlemez).
 *   Cikti   : r0 = durum: GFX_ST_HALF | GFX_ST_SWAP | GFX_ST_BUSY bitleri
 *   Bozar   : r1-r3, r12
 *   Kesme   : guvenli degil (kilit alir; yalnizca gorevden)
 */
        .section .text.gfx_status, "ax", %progbits
        .global gfx_status
        .type   gfx_status, %function
        .thumb_func
gfx_status:
        push    {r4, lr}
        ldr     r0, =gpu_mutex
        bl      os_mutex_lock
        bl      spi2_select
        movs    r0, #GPU_OP_GFX_STATUS
        bl      spi2_xfer               /* bu baytta gelen: tus bayti (atilir) */
        movs    r0, #GPU_OP_NOP
        bl      spi2_xfer               /* bu baytta gelen: durum */
        mov     r4, r0
        bl      spi2_deselect
        ldr     r0, =gpu_mutex
        bl      os_mutex_unlock
        mov     r0, r4
        pop     {r4, pc}
        .size   gfx_status, . - gfx_status
        .ltorg

/*
 * void gfx_send(const uint8_t *buf, uint32_t len)
 *   Tamponu tek NSS cercevesinde gonderir. Tampon TAM komutlardan olusmalidir
 *   (yarim komut NSS yukselince FPGA'da iptal olur).
 *   Girdi   : r0 = tampon, r1 = bayt sayisi (0 olabilir)
 *   Bozar   : r0-r3, r12
 *   Kesme   : guvenli degil (kilit alir; yalnizca gorevden)
 */
        .section .text.gfx_send, "ax", %progbits
        .global gfx_send
        .type   gfx_send, %function
        .thumb_func
gfx_send:
        push    {r4, r5, r6, lr}
        mov     r4, r0
        mov     r5, r1
        ldr     r0, =gpu_mutex
        bl      os_mutex_lock
        bl      spi2_select
1:      cbz     r5, 2f
        ldrb    r0, [r4], #1
        bl      spi2_xfer
        subs    r5, r5, #1
        b       1b
2:      bl      spi2_deselect
        ldr     r0, =gpu_mutex
        bl      os_mutex_unlock
        pop     {r4, r5, r6, pc}
        .size   gfx_send, . - gfx_send
        .ltorg

/*
 * void gfx_mode_impl(uint8_t mode)
 *   GFX_MODE komutunu KILITSIZ gonderir. Yalnizca kernel/panic.S cagirir:
 *   panik ekrani metin modundadir, grafik modunda kalinirsa gorunmezdi.
 *   Girdi   : r0 = GFX_MODE_TEXT / GFX_MODE_GFX / GFX_MODE_OVERLAY
 *   Bozar   : r0-r3, r12
 *   Kesme   : guvenli degil
 */
        .section .text.gfx_mode_impl, "ax", %progbits
        .global gfx_mode_impl
        .type   gfx_mode_impl, %function
        .thumb_func
gfx_mode_impl:
        push    {r4, lr}
        mov     r4, r0
        bl      spi2_select
        movs    r0, #GPU_OP_GFX_MODE
        bl      spi2_xfer
        mov     r0, r4
        bl      spi2_xfer
        bl      spi2_deselect
        pop     {r4, pc}
        .size   gfx_mode_impl, . - gfx_mode_impl
