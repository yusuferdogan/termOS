/*
 * flash.S — dahili flash surucusu: sektor silme ve sozcuk yazma
 *
 * Yalnizca dosya sistemine ayrilan iki sektore dokunur:
 *   sektor 10  0x080C0000 - 0x080DFFFF  (128 KB)
 *   sektor 11  0x080E0000 - 0x080FFFFF  (128 KB)
 * Program kodu sektor 0-9'dadir (linker FLASH uzunlugu 768 KB). Bu dosyadaki
 * her fonksiyon sektor numarasini / adresini denetler ve bu araligin disindaki
 * istegi HICBIR yazmaca dokunmadan reddeder: yanlis bir arguman isletim
 * sisteminin kendisini silemez.
 *
 * Flash'in kurallari (RM0090 bolum 3.6):
 *   - Yazmak yalnizca bitleri 1'den 0'a cevirebilir. 0'i 1 yapmanin tek yolu
 *     sektorun TAMAMINI silmektir (hepsi 0xFF olur).
 *   - Silme ~1-2 saniye surer. Bu sirada flash okunamaz; kod flash'ta
 *     calistigi icin islemci ilk komut okumasinda bekler: butun sistem
 *     (kesmeler dahil) silme bitene kadar durur.
 *   - Kontrol yazmaci kilitlidir; KEYR'a iki anahtar yazilarak acilir.
 *
 * Yazma genisligi 32 bit (PSIZE = 10): 2,7-3,6 V besleme icin (kartta 3 V).
 *
 * Yazmac ofsetleri ve bitleri ST'nin CMSIS basligiyla (stm32f407xx.h)
 * karsilastirildi. Anahtar degerleri o baslikta yok; RM0090 3.9.2'den.
 *
 * Bu fonksiyonlar yeniden girisli degildir: cagiran dosya sistemi kilidini tutar.
 */

#include "stm32f407_regs.inc"
#include "kernel_layout.h"

        .syntax unified
        .cpu    cortex-m4
        .thumb

        .equ    BSY_WAIT_LOOPS, 0x08000000      /* mesgul bekleme siniri (~saniyeler) */

        .section .bss.flash, "aw", %nobits
        .balign 4
        .global flash_last_sr
flash_last_sr:  .space  4               /* son islemden sonraki FLASH_SR (hata ayiklama) */

/*
 * void flash_init(void)
 *   Islemcinin cevrim sayacini (DWT CYCCNT) acar; silme suresi bununla olculur
 *   (silme sirasinda SysTick kesmeleri kacar, os_uptime_ms guvenilmez).
 *   Bozar: r0-r1. Kesme: acilista bir kez.
 */
        .section .text.flash_init, "ax", %progbits
        .global flash_init
        .type   flash_init, %function
        .thumb_func
flash_init:
        ldr     r0, =SCB_DEMCR
        ldr     r1, [r0]
        orr     r1, r1, #SCB_DEMCR_TRCENA
        str     r1, [r0]
        ldr     r0, =DWT_BASE
        movs    r1, #0
        str     r1, [r0, #DWT_CYCCNT]
        ldr     r1, [r0, #DWT_CTRL]
        orr     r1, r1, #DWT_CTRL_CYCCNTENA
        str     r1, [r0, #DWT_CTRL]
        bx      lr
        .size   flash_init, . - flash_init
        .ltorg

/*
 * uint32_t cyc_read(void)
 *   Cikti: r0 = islemci cevrim sayaci (168 MHz'de ~25 saniyede bir sarar).
 *   Bozar: yok. Kesme: guvenli.
 */
        .section .text.cyc_read, "ax", %progbits
        .global cyc_read
        .type   cyc_read, %function
        .thumb_func
cyc_read:
        ldr     r0, =DWT_BASE
        ldr     r0, [r0, #DWT_CYCCNT]
        bx      lr
        .size   cyc_read, . - cyc_read
        .ltorg

/*
 * flash_unlock (ic) — kontrol yazmacinin kilidini acar, eski hata bayraklarini siler
 *   Girdi : r3 = FLASH_R_BASE
 *   Cikti : Z = 1 acildi, Z = 0 kilit acilmadi
 *   Bozar : r12
 */
        .section .text.flash_unlock, "ax", %progbits
        .type   flash_unlock, %function
        .thumb_func
flash_unlock:
        ldr     r12, [r3, #FLASH_CR]
        tst     r12, #FLASH_CR_LOCK
        beq     1f                      /* zaten acik */
        ldr     r12, =FLASH_KEY1
        str     r12, [r3, #FLASH_KEYR]
        ldr     r12, =FLASH_KEY2
        str     r12, [r3, #FLASH_KEYR]
1:      mov     r12, #FLASH_SR_ERRORS
        str     r12, [r3, #FLASH_SR]    /* bayraklar 1 yazilarak silinir */
        ldr     r12, [r3, #FLASH_CR]
        tst     r12, #FLASH_CR_LOCK     /* Z = 1: kilit acik */
        bx      lr
        .size   flash_unlock, . - flash_unlock
        .ltorg

/*
 * flash_wait (ic) — islem bitene kadar bekler
 *   Girdi : r3 = FLASH_R_BASE
 *   Cikti : r12 = FLASH_SR'nin hata bitleri (0 = sorunsuz); zaman asiminda
 *           FLASH_SR_BSY biti de 1 doner. Z bayragi = 1: hata yok.
 *   Bozar : r2
 */
        .section .text.flash_wait, "ax", %progbits
        .type   flash_wait, %function
        .thumb_func
flash_wait:
        mov     r2, #BSY_WAIT_LOOPS
1:      ldr     r12, [r3, #FLASH_SR]
        tst     r12, #FLASH_SR_BSY
        beq     2f
        subs    r2, r2, #1
        bne     1b
2:      ldr     r2, =flash_last_sr
        str     r12, [r2]
        ldr     r2, =(FLASH_SR_ERRORS | FLASH_SR_BSY)
        ands    r12, r12, r2            /* Z = 1: hata yok */
        bx      lr
        .size   flash_wait, . - flash_wait
        .ltorg

/*
 * flash_finish (ic) — kontrol yazmacini kilitler, veri onbellegini bosaltir
 *   Flash icerigi degisince ART hizlandiricinin veri onbelleginde eski baytlar
 *   kalabilir; geri okuyup dogrulama yanlis sonuc vermesin diye onbellek
 *   kapatilip sifirlanir ve eski ayariyla yeniden acilir (DCRST yalnizca
 *   onbellek kapaliyken yazilabilir).
 *   Girdi : r3 = FLASH_R_BASE
 *   Bozar : r2, r12
 */
        .section .text.flash_finish, "ax", %progbits
        .type   flash_finish, %function
        .thumb_func
flash_finish:
        mov     r12, #FLASH_CR_LOCK
        str     r12, [r3, #FLASH_CR]    /* PG / SER temizlenir, kilit kapanir */
        ldr     r12, [r3, #FLASH_ACR]
        bic     r2, r12, #FLASH_ACR_DCEN
        str     r2, [r3, #FLASH_ACR]
        orr     r2, r2, #FLASH_ACR_DCRST
        str     r2, [r3, #FLASH_ACR]
        bic     r2, r2, #FLASH_ACR_DCRST
        str     r2, [r3, #FLASH_ACR]
        str     r12, [r3, #FLASH_ACR]   /* eski ayar */
        bx      lr
        .size   flash_finish, . - flash_finish
        .ltorg

/*
 * int flash_erase_sector(uint32_t sector)
 *   Sektoru siler (butun baytlar 0xFF). ~1-2 s; bu surede sistem durur.
 *   Girdi   : r0 = sektor numarasi; yalnizca FLASH_FS_SECTOR_A / _B kabul edilir
 *   Cikti   : r0 = 0; gecersiz sektor, kilit acilmadi ya da flash hata
 *             bildirdiyse -1 (ayrinti: flash_last_sr)
 *   Bozar   : r1-r3, r12
 *   Kesme   : gorevden cagrilir; yeniden girisli degil (cagiran kilit tutar)
 */
        .section .text.flash_erase_sector, "ax", %progbits
        .global flash_erase_sector
        .type   flash_erase_sector, %function
        .thumb_func
flash_erase_sector:
        cmp     r0, #FLASH_FS_SECTOR_A
        beq     1f
        cmp     r0, #FLASH_FS_SECTOR_B
        beq     1f
        mvn     r0, #0                  /* izin verilmeyen sektor: hicbir seye dokunma */
        bx      lr
1:      push    {r4, lr}
        ldr     r3, =FLASH_R_BASE
        bl      flash_unlock
        bne     8f
        bl      flash_wait              /* onceki islem bitmis olmali */
        bne     8f
        lsls    r4, r0, #FLASH_CR_SNB_SHIFT
        orr     r4, r4, #FLASH_CR_SER
        orr     r4, r4, #FLASH_CR_PSIZE_32
        str     r4, [r3, #FLASH_CR]     /* silinecek sektoru sec */
        orr     r4, r4, #FLASH_CR_STRT
        str     r4, [r3, #FLASH_CR]     /* baslat: sistem burada ~1-2 s durur */
        bl      flash_wait
        mov     r4, r12
        bl      flash_finish
        cbnz    r4, 9f
        movs    r0, #0
        pop     {r4, pc}
8:      bl      flash_finish
9:      mvn     r0, #0
        pop     {r4, pc}
        .size   flash_erase_sector, . - flash_erase_sector
        .ltorg

/*
 * int flash_write(uint32_t addr, const void *src, uint32_t words)
 *   Silinmis alana 32 bitlik sozcukler yazar.
 *   Girdi   : r0 = hedef adres (4'un kati), r1 = kaynak (4'e hizali),
 *             r2 = sozcuk sayisi. [addr, addr + 4 * words) tamamen dosya
 *             sistemi sektorlerinin icinde olmalidir.
 *   Cikti   : r0 = 0; gecersiz arguman, kilit ya da flash hatasinda -1
 *             (hatada yazma o sozcukte kesilir)
 *   Bozar   : r1-r3, r12
 *   Kesme   : flash_erase_sector ile ayni
 */
        .section .text.flash_write, "ax", %progbits
        .global flash_write
        .type   flash_write, %function
        .thumb_func
flash_write:
        push    {r4-r6, lr}
        orr     r3, r0, r1
        tst     r3, #3
        bne     9f                      /* hizasiz */
        ldr     r3, =FLASH_FS_ADDR_A
        subs    r3, r0, r3              /* r3 = alanin basina gore ofset */
        blo     9f
        ldr     r12, =(2 * FLASH_FS_SECTOR_SIZE)
        cmp     r3, r12
        bhs     9f
        subs    r12, r12, r3            /* r12 = alanin sonuna kalan bayt */
        cmp     r2, r12, lsr #2
        bhi     9f                      /* sona tasiyor */
        mov     r4, r0                  /* r4 = hedef */
        mov     r5, r1                  /* r5 = kaynak */
        mov     r6, r2                  /* r6 = kalan sozcuk */
        ldr     r3, =FLASH_R_BASE
        bl      flash_unlock
        bne     8f
        bl      flash_wait
        bne     8f
        movs    r0, #0
        cbz     r6, 7f
        ldr     r12, =(FLASH_CR_PG | FLASH_CR_PSIZE_32)
        str     r12, [r3, #FLASH_CR]
1:      ldr     r1, [r5], #4
        str     r1, [r4], #4            /* flash'a yazma: programlamayi baslatir */
        bl      flash_wait
        bne     8f
        subs    r6, r6, #1
        bne     1b
        movs    r0, #0
7:      bl      flash_finish
        pop     {r4-r6, pc}
8:      bl      flash_finish
9:      mvn     r0, #0
        pop     {r4-r6, pc}
        .size   flash_write, . - flash_write
        .ltorg
