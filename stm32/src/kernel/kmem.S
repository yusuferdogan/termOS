/*
 * kmem.S — sabit bloklu bellek ayirici
 *
 * malloc yok; cekirdegin dinamik bellek ihtiyaci buradan karsilanir. Havuz
 * KMEM_BLOCKS adet, her biri KMEM_BLOCK_SIZE baytlik bloktan olusur (64 x 512
 * = 32 KB, SRAM'de). Butun bloklar ayni boyda oldugu icin parcalanma
 * (fragmentation) olmaz ve ayirma / birakma sabit surelidir.
 *
 * Hangi blogun dolu oldugu bir bit haritasinda tutulur (kmem_map: 2 sozcuk,
 * bit = 1 dolu). Bos blok arama: sozcugun tersinde en dusuk 1 biti bulunur
 * (RBIT + CLZ). Harita sayesinde kmem_free ayni blogun iki kez birakilmasini
 * ve havuz disi / hizasiz adresleri reddeder.
 *
 * Ilk kullanicisi procfs'tir (dosya icerigini uretmek icin gecici tampon).
 */

#include "kernel_layout.h"

        .syntax unified
        .cpu    cortex-m4
        .thumb

        .equ    MAP_WORDS, (KMEM_BLOCKS / 32)
        .equ    POOL_BYTES, (KMEM_BLOCKS * KMEM_BLOCK_SIZE)

        .section .bss.kmem, "aw", %nobits
        .balign 8
kmem_pool:      .space  POOL_BYTES
kmem_map:       .space  MAP_WORDS * 4   /* acilista 0: hepsi bos */

/*
 * void *kmem_alloc(void)
 *   Bos bir blok ayirir. Icerik sifirlanmaz.
 *   Cikti   : r0 = blok adresi (8'e hizali); bos blok yoksa 0
 *   Bozar   : r1-r3, r12
 *   Kesme   : gorevden cagrilir (ayricalikli). Harita degisirken kesmeler
 *             kisa sure kapatilir; kesme icinden cagrilmaz.
 */
        .section .text.kmem_alloc, "ax", %progbits
        .global kmem_alloc
        .type   kmem_alloc, %function
        .thumb_func
kmem_alloc:
        ldr     r1, =kmem_map
        movs    r0, #0                  /* r0 = sozcuk numarasi */
        cpsid   i
1:      ldr     r2, [r1, r0, lsl #2]
        mvns    r3, r2                  /* r3 = bos bitler */
        bne     2f
        adds    r0, r0, #1
        cmp     r0, #MAP_WORDS
        blo     1b
        cpsie   i
        movs    r0, #0                  /* havuz dolu */
        bx      lr
2:      rbit    r3, r3
        clz     r3, r3                  /* r3 = en dusuk bos bitin numarasi */
        movs    r12, #1
        lsl     r12, r12, r3
        orr     r2, r2, r12
        str     r2, [r1, r0, lsl #2]    /* dolu olarak isaretle */
        cpsie   i
        add     r0, r3, r0, lsl #5      /* blok numarasi = sozcuk * 32 + bit */
        ldr     r1, =kmem_pool
        add     r0, r1, r0, lsl #KMEM_BLOCK_SHIFT
        bx      lr
        .size   kmem_alloc, . - kmem_alloc
        .ltorg

/*
 * int kmem_free(void *block)
 *   Blogu havuza geri verir.
 *   Girdi   : r0 = kmem_alloc'un dondurdugu adres
 *   Cikti   : r0 = 0; adres havuzda degilse, blok basini gostermiyorsa ya da
 *             blok zaten bossa -1 (harita degismez)
 *   Bozar   : r1-r3, r12
 *   Kesme   : kmem_alloc ile ayni
 */
        .section .text.kmem_free, "ax", %progbits
        .global kmem_free
        .type   kmem_free, %function
        .thumb_func
kmem_free:
        ldr     r1, =kmem_pool
        subs    r0, r0, r1              /* havuz icindeki ofset */
        cmp     r0, #POOL_BYTES
        bhs     9f
        lsls    r1, r0, #(32 - KMEM_BLOCK_SHIFT)
        bne     9f                      /* blok basi degil */
        lsrs    r0, r0, #KMEM_BLOCK_SHIFT       /* blok numarasi */
        lsrs    r1, r0, #5              /* sozcuk */
        and     r0, r0, #31             /* bit */
        movs    r3, #1
        lsls    r3, r3, r0
        ldr     r12, =kmem_map
        cpsid   i
        ldr     r2, [r12, r1, lsl #2]
        tst     r2, r3
        beq     8f                      /* zaten bos: cift birakma */
        bics    r2, r2, r3
        str     r2, [r12, r1, lsl #2]
        cpsie   i
        movs    r0, #0
        bx      lr
8:      cpsie   i
9:      mvn     r0, #0
        bx      lr
        .size   kmem_free, . - kmem_free
        .ltorg

/*
 * uint32_t kmem_free_count(void)
 *   Cikti   : r0 = bos blok sayisi
 *   Bozar   : r1-r3
 *   Kesme   : guvenli (yalnizca okur; sonuc anlik bir goruntudur)
 */
        .section .text.kmem_free_count, "ax", %progbits
        .global kmem_free_count
        .type   kmem_free_count, %function
        .thumb_func
kmem_free_count:
        ldr     r1, =kmem_map
        movs    r0, #KMEM_BLOCKS
        movs    r2, #MAP_WORDS
1:      ldr     r3, [r1], #4
2:      cbz     r3, 3f
        subs    r0, r0, #1              /* her dolu bit icin bir eksilt */
        sub     r12, r3, #1
        ands    r3, r3, r12             /* en dusuk 1 bitini sil */
        b       2b
3:      subs    r2, r2, #1
        bne     1b
        bx      lr
        .size   kmem_free_count, . - kmem_free_count
        .ltorg
