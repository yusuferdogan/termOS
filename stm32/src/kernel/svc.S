/*
 * svc.S — sistem cagrisi girisi ve dagiticisi
 *
 * Ayricaliksiz gorev cekirdege yalnizca "svc #n" komutuyla girer (kullanici
 * tarafindaki sarmalayicilar: lib/syscall.S). Akis:
 *
 *   gorev (ayricaliksiz)      sys_write:  svc #7 ; bx lr
 *        |  islemci R0-R3, R12, LR, PC, xPSR'yi gorevin yiginina kaydeder
 *        v
 *   SVC_Handler (kesme modu)  numarayi okur (kayitli PC'nin 2 bayt gerisindeki
 *        |                    komutun alt bayti), gecerliyse gorevi AYRICALIKLI
 *        |                    yapar ve donus adresini k_svc_enter'a cevirir
 *        v
 *   k_svc_enter (thread modu, ayricalikli, gorevin KENDI yigininda)
 *        |                    tablodaki cekirdek fonksiyonunu cagirir
 *        |                    (R0-R3 = argumanlar, donus R0), sonra ayricaligi
 *        v                    geri birakir ve svc'den sonraki komuta doner
 *   gorev (ayricaliksiz)      ... bx lr
 *
 * Neden is SVC_Handler'in icinde yapilmiyor ("sicrama tahtasi"): cekirdegin
 * engelleyen fonksiyonlari (os_sleep, semafor, kuyruk) gorevi PendSV ile
 * uyutur; PendSV en dusuk oncelikli istisna oldugu icin baska bir istisna
 * isleyicisinin icindeyken giremez. Cekirdek fonksiyonu thread modunda
 * calisinca Asama 5'in butun kodu degismeden kullanilir.
 *
 * SVC_Handler'dan k_svc_enter'a iki bilgi R12 ile tasinir (AAPCS'te R12
 * cagrilar arasinda korunmaz, sarmalayici bir fonksiyon oldugu icin bos):
 *   R12 = svc'den sonraki komutun adresi | cagiranin eski ayricalik biti
 * (Adresin bit 0'i yiginda hep 0'dir.) Boylece ayricalikli bir gorev de
 * (ornegin ktest) svc kullanabilir ve donuste ayricalikli kalir.
 *
 * Ayricalik biti gorev basinadir: PendSV her gorevin CONTROL'unu saklar; bir
 * gorev cekirdek fonksiyonunun icinde (ayricalikli) uyurken baska bir gorev
 * ayricaliksiz calisabilir.
 *
 * Sinir: MPU kullanilmadigi icin ayricaliksiz gorev cekirdek belleginin
 * tamamini okuyup yazabilir. Korunan sey kesme maskeleri ve sistem yazmaclaridir.
 */

#include "stm32f407_regs.inc"
#include "kernel_layout.h"

        .syntax unified
        .cpu    cortex-m4
        .thumb

        .equ    SVC_INSN_BYTES, 2       /* "svc #n" 16 bitlik bir komuttur; alt bayti n */

/*
 * SVC_Handler — "svc #n" istisnasi
 *   Yalnizca PSP kullanan koddan (gorevlerden) gelen cagrilari isler; cekirdek
 *   baslamadan ya da bir kesmenin icinden gelen svc yok sayilir.
 *   Gecersiz numarada gorevin R0'ina -E_NOSYS yazar ve doner.
 *   Bozar: r0-r3 (islemci zaten sakladi)
 */
        .section .text.SVC_Handler, "ax", %progbits
        .global SVC_Handler
        .type   SVC_Handler, %function
        .thumb_func
SVC_Handler:
        tst     lr, #EXC_RETURN_PSP_BIT
        beq     2f
        mrs     r0, psp                 /* r0 = gorevin istisna cercevesi */
        ldr     r1, [r0, #HWF_PC]       /* svc'den sonraki komutun adresi */
        ldrb    r2, [r1, #-SVC_INSN_BYTES]      /* numara */
        cmp     r2, #SYSNO_COUNT
        bhs     1f
        mrs     r3, control
        and     r2, r3, #CONTROL_NPRIV
        orr     r1, r1, r2
        str     r1, [r0, #HWF_R12]      /* R12 = donus adresi | eski ayricalik biti */
        ldr     r1, =k_svc_enter
        bic     r1, r1, #1              /* yigindaki PC'de bit 0 = 0 */
        str     r1, [r0, #HWF_PC]
        bic     r3, r3, #CONTROL_NPRIV
        msr     control, r3             /* donuste thread modu ayricalikli */
        bx      lr
1:      mvn     r1, #(E_NOSYS - 1)      /* -E_NOSYS */
        str     r1, [r0, #HWF_R0]
2:      bx      lr
        .size   SVC_Handler, . - SVC_Handler
        .ltorg

/*
 * k_svc_enter — sistem cagrisinin thread modundaki yarisi (C'den cagrilmaz)
 *   Girdi   : r0-r3 = cagri argumanlari, r12 = donus adresi | eski ayricalik
 *             biti, lr = sarmalayiciyi cagiranin donus adresi (korunur)
 *   Cikti   : r0 = cagrinin sonucu
 *   Bozar   : r1-r3, r12 (AAPCS'in zaten serbest biraktiklari)
 *   Kesme   : her an bolunebilir; durumu gorevin yiginindadir
 */
        .section .text.k_svc_enter, "ax", %progbits
        .global k_svc_enter
        .type   k_svc_enter, %function
        .thumb_func
k_svc_enter:
        push    {r12, lr}               /* yigin 8'e hizali kalir */
        bic     r12, r12, #1
        ldrb    r12, [r12, #-SVC_INSN_BYTES]    /* numara (SVC_Handler sinirini denetledi) */
        ldr     lr, =k_syscall_table
        ldr     r12, [lr, r12, lsl #2]
        blx     r12
        pop     {r12, lr}
        tst     r12, #CONTROL_NPRIV
        beq     1f                      /* cagiran ayricalikliydi: oyle kalir */
        mrs     r1, control
        orr     r1, r1, #CONTROL_NPRIV
        msr     control, r1             /* ayricaligi geri birak */
        isb
1:      orr     r12, r12, #1            /* Thumb */
        bx      r12
        .size   k_svc_enter, . - k_svc_enter
        .ltorg

/*
 * Cekirdek tarafindaki kucuk cagri govdeleri. Hepsi k_svc_enter'dan,
 * ayricalikli thread modunda cagrilir; r0 = sonuc.
 */
        .section .text.k_sys_small, "ax", %progbits

        .type   k_sys_nosys, %function
        .thumb_func
k_sys_nosys:                            /* henuz yazilmamis cagri */
        mvn     r0, #(E_NOSYS - 1)
        bx      lr

        .type   k_sys_sleep, %function
        .thumb_func
k_sys_sleep:                            /* r0 = ms */
        push    {r4, lr}
        bl      os_sleep
        movs    r0, #0
        pop     {r4, pc}

        .type   k_sys_yield, %function
        .thumb_func
k_sys_yield:
        push    {r4, lr}
        bl      os_yield
        movs    r0, #0
        pop     {r4, pc}

/*
 * int k_user_range_ok(uint32_t addr, uint32_t len, uint32_t need_write)
 *   Sistem cagrisina verilen bir tamponun gecerli bir bellek bolgesinin
 *   tamamen icinde olup olmadigina bakar: RAM ya da CCM; yalnizca okunacaksa
 *   flash da olur. Bellek KORUMASI degildir (MPU yok); bozuk bir isaretcinin
 *   cekirdegi cokertmesini onler.
 *   Girdi   : r0 = adres, r1 = uzunluk (bayt), r2 = 0 okunacak / 1 yazilacak
 *   Cikti   : r0 = 1 gecerli, 0 gecersiz
 *   Bozar   : r1-r3, r12
 *   Kesme   : guvenli (durum tutmaz)
 */
        .section .text.k_user_range_ok, "ax", %progbits
        .global k_user_range_ok
        .type   k_user_range_ok, %function
        .thumb_func
k_user_range_ok:
        ldr     r3, =MEM_RAM_BASE
        ldr     r12, =MEM_RAM_SIZE
        subs    r3, r0, r3              /* r3 = bolge icindeki ofset */
        cmp     r3, r12
        bhs     1f
        subs    r12, r12, r3            /* bolgenin sonuna kadar kalan */
        cmp     r1, r12
        bls     9f
        b       8f
1:      ldr     r3, =MEM_CCM_BASE
        ldr     r12, =MEM_CCM_SIZE
        subs    r3, r0, r3
        cmp     r3, r12
        bhs     2f
        subs    r12, r12, r3
        cmp     r1, r12
        bls     9f
        b       8f
2:      cbnz    r2, 8f                  /* flash'a yazilamaz */
        ldr     r3, =MEM_FLASH_BASE
        ldr     r12, =MEM_FLASH_SIZE
        subs    r3, r0, r3
        cmp     r3, r12
        bhs     8f
        subs    r12, r12, r3
        cmp     r1, r12
        bls     9f
8:      movs    r0, #0
        bx      lr
9:      movs    r0, #1
        bx      lr
        .size   k_user_range_ok, . - k_user_range_ok
        .ltorg

/* ---- cagri tablosu: indeks = SYSNO_* ---- */
        .section .rodata.k_syscall_table, "a", %progbits
        .balign 4
        .weak   k_sys_read              /* tty gelene kadar (Asama 7 adim 3) -E_NOSYS */
        .weak   k_sys_write
        .weak   k_sys_tty_mode
        .thumb_set k_sys_read, k_sys_nosys
        .thumb_set k_sys_write, k_sys_nosys
        .thumb_set k_sys_tty_mode, k_sys_nosys
k_syscall_table:
        .word   k_task_exit             /*  0 exit */
        .word   k_sys_sleep             /*  1 sleep(ms) */
        .word   k_sys_yield             /*  2 yield */
        .word   os_current_id           /*  3 getpid */
        .word   k_sys_nosys             /*  4 open      (Asama 8) */
        .word   k_sys_nosys             /*  5 close     (Asama 8) */
        .word   k_sys_read              /*  6 read(fd, buf, n)   tty/tty.c */
        .word   k_sys_write             /*  7 write(fd, buf, n)  tty/tty.c */
        .word   k_sys_nosys             /*  8 lseek     (Asama 8) */
        .word   k_sys_nosys             /*  9 mkdir     (Asama 9) */
        .word   k_sys_nosys             /* 10 unlink    (Asama 9) */
        .word   k_sys_nosys             /* 11 rename    (Asama 9) */
        .word   k_sys_nosys             /* 12 stat      (Asama 8) */
        .word   k_sys_nosys             /* 13 readdir   (Asama 8) */
        .word   k_sys_nosys             /* 14 chdir     (Asama 8) */
        .word   k_sys_nosys             /* 15 getcwd    (Asama 8) */
        .word   k_sys_nosys             /* 16 sync      (Asama 10) */
        .word   k_sys_tty_mode          /* 17 tty_mode(mode)     tty/tty.c */
        .word   os_uptime_ms            /* 18 uptime_ms */
        .if     (. - k_syscall_table) != (SYSNO_COUNT * 4)
        .error  "k_syscall_table boyu SYSNO_COUNT ile uyusmuyor"
        .endif
