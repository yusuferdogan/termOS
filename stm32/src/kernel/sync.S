/*
 * sync.S — mutex, sayan semafor, mesaj kuyrugu
 *
 * Ortak yapi: bekleyen gorev BLOCKED olur ve TCB_WAIT alanina bekledigi
 * nesnenin ADRESI yazilir. Nesne serbest kalinca o adresi bekleyen butun
 * gorevler READY yapilir; her biri uyaninca kosulu YENIDEN dener (biri alir,
 * digerleri tekrar bekler). Ayri bekleme listesi tutulmaz: en fazla 8 gorev
 * oldugu icin tabloyu taramak yeterince hizlidir.
 *
 * Kritik bolgeler kesmeler kapatilarak (CPSID/CPSIE) korunur ve birkac
 * komut uzunlugundadir.
 *
 * Sure argumani (timeout): OS_NO_WAIT (0) = bekleme, hemen don;
 * OS_WAIT_FOREVER = suresiz; diger = en fazla o kadar ms. Baska bir gorev
 * araya girip kaynagi kaparsa sure bastan sayilir (toplam bekleme uzayabilir).
 *
 * Kesme icinden cagrilabilenler: os_sem_post, ve OS_NO_WAIT ile
 * os_queue_send / os_queue_recv. Digerleri yalnizca gorevden cagrilir.
 */

#include "stm32f407_regs.inc"
#include "kernel_layout.h"

        .syntax unified
        .cpu    cortex-m4
        .thumb

/*
 * k_block — (cekirdek ici) calisan gorevi bir nesne uzerinde beklet
 *   Girdi   : r0 = nesne adresi, r1 = sure (OS_WAIT_FOREVER ya da ms; 0 OLAMAZ)
 *             Kesmeler KAPALI cagrilir.
 *   Cikti   : r0 = 0 nesne serbest kaldi (yeniden dene), 1 zaman asimi
 *             Kesmeler ACIK doner.
 *   Bozar   : r1-r3
 */
        .section .text.k_block, "ax", %progbits
        .global k_block
        .type   k_block, %function
        .thumb_func
k_block:
        adds    r2, r1, #1              /* OS_WAIT_FOREVER (0xFFFFFFFF) + 1 = 0 mi */
        it      eq
        moveq   r1, #0                  /* TCB_WAKE = 0: suresiz */
        ldr     r3, =k_current
        ldr     r3, [r3]
        str     r0, [r3, #TCB_WAIT]
        str     r1, [r3, #TCB_WAKE]
        movs    r2, #0
        str     r2, [r3, #TCB_MSG]
        movs    r2, #TASK_BLOCKED
        strb    r2, [r3, #TCB_STATE]
        ldr     r1, =SCB_ICSR
        mov     r2, #SCB_ICSR_PENDSVSET
        str     r2, [r1]
        cpsie   i
        isb                             /* baska goreve gecilir; uyaninca buradan devam */
        ldr     r0, [r3, #TCB_MSG]      /* r3 baglamla birlikte geri geldi */
        bx      lr
        .size   k_block, . - k_block
        .ltorg

/*
 * k_wake_all — (cekirdek ici) bir nesneyi bekleyen butun gorevleri uyandir
 *   Girdi   : r0 = nesne adresi. Kesmeler KAPALI cagrilir.
 *   Cikti   : yok (r0 korunur)
 *   Bozar   : r1-r3, r12
 */
        .section .text.k_wake_all, "ax", %progbits
        .global k_wake_all
        .type   k_wake_all, %function
        .thumb_func
k_wake_all:
        ldr     r1, =k_tasks
        movs    r2, #OS_MAX_TASKS
        movs    r12, #0                 /* uyanan oldu mu */
1:      ldrb    r3, [r1, #TCB_STATE]
        cmp     r3, #TASK_BLOCKED
        bne     2f
        ldr     r3, [r1, #TCB_WAIT]
        cmp     r3, r0
        bne     2f
        movs    r3, #0
        str     r3, [r1, #TCB_WAIT]
        str     r3, [r1, #TCB_WAKE]
        str     r3, [r1, #TCB_MSG]
        movs    r3, #TASK_READY
        strb    r3, [r1, #TCB_STATE]
        movs    r12, #1
2:      adds    r1, r1, #TCB_SIZE
        subs    r2, r2, #1
        bne     1b
        cmp     r12, #0
        beq     3f
        ldr     r1, =k_started
        ldr     r1, [r1]
        cbz     r1, 3f
        ldr     r1, =SCB_ICSR
        mov     r2, #SCB_ICSR_PENDSVSET
        str     r2, [r1]                /* kesmeler acilinca zamanlayici calisir */
3:      bx      lr
        .size   k_wake_all, . - k_wake_all
        .ltorg

/* ======================================================================== */
/* Mutex: tek sozcuk; 0 = serbest, degilse sahibinin TCB adresi.           */
/* Ic ice (ayni gorevin iki kez) kilitleme YOK: ikinci deneme kilitlenir.   */
/* ======================================================================== */

/*
 * int os_mutex_lock(os_mutex_t *m)
 *   Kilidi alir; baskasindaysa serbest kalana kadar bekler.
 *   Girdi: r0 = mutex. Cikti: r0 = 0. Bozar: r1-r3, r12.
 */
        .section .text.os_mutex_lock, "ax", %progbits
        .global os_mutex_lock
        .type   os_mutex_lock, %function
        .thumb_func
os_mutex_lock:
        push    {r4, lr}
        mov     r4, r0
1:      cpsid   i
        ldr     r1, [r4]
        cbnz    r1, 2f
        ldr     r1, =k_current
        ldr     r1, [r1]
        str     r1, [r4]                /* sahibi biziz */
        cpsie   i
        movs    r0, #0
        pop     {r4, pc}
2:      mov     r0, r4
        mvn     r1, #0                  /* OS_WAIT_FOREVER */
        bl      k_block
        b       1b                      /* uyandik: yeniden dene */
        .size   os_mutex_lock, . - os_mutex_lock
        .ltorg

/*
 * int os_mutex_trylock(os_mutex_t *m)
 *   Beklemeden dener. Girdi: r0 = mutex. Cikti: r0 = 0 alindi, -1 mesgul.
 *   Bozar: r1-r2.
 */
        .section .text.os_mutex_trylock, "ax", %progbits
        .global os_mutex_trylock
        .type   os_mutex_trylock, %function
        .thumb_func
os_mutex_trylock:
        cpsid   i
        ldr     r1, [r0]
        cbnz    r1, 1f
        ldr     r1, =k_current
        ldr     r1, [r1]
        str     r1, [r0]
        cpsie   i
        movs    r0, #0
        bx      lr
1:      cpsie   i
        mvn     r0, #0
        bx      lr
        .size   os_mutex_trylock, . - os_mutex_trylock
        .ltorg

/*
 * int os_mutex_unlock(os_mutex_t *m)
 *   Kilidi birakir ve bekleyenleri uyandirir.
 *   Girdi: r0 = mutex. Cikti: r0 = 0; kilit cagiranin degilse -1 (dokunulmaz).
 *   Bozar: r1-r3, r12.
 */
        .section .text.os_mutex_unlock, "ax", %progbits
        .global os_mutex_unlock
        .type   os_mutex_unlock, %function
        .thumb_func
os_mutex_unlock:
        push    {r4, lr}
        cpsid   i
        ldr     r1, [r0]
        ldr     r2, =k_current
        ldr     r2, [r2]
        cmp     r1, r2
        bne     1f
        movs    r1, #0
        str     r1, [r0]
        bl      k_wake_all
        cpsie   i
        isb
        movs    r0, #0
        pop     {r4, pc}
1:      cpsie   i
        mvn     r0, #0
        pop     {r4, pc}
        .size   os_mutex_unlock, . - os_mutex_unlock
        .ltorg

/* ======================================================================== */
/* Sayan semafor: { sayac, ust sinir }                                      */
/* ======================================================================== */

/*
 * void os_sem_init(os_sem_t *s, uint32_t initial, uint32_t max)
 *   Girdi: r0 = semafor, r1 = baslangic sayaci, r2 = ust sinir. Bozar: yok.
 */
        .section .text.os_sem_init, "ax", %progbits
        .global os_sem_init
        .type   os_sem_init, %function
        .thumb_func
os_sem_init:
        str     r1, [r0, #SEM_COUNT]
        str     r2, [r0, #SEM_MAX]
        bx      lr
        .size   os_sem_init, . - os_sem_init

/*
 * int os_sem_wait(os_sem_t *s, uint32_t timeout_ms)
 *   Sayac > 0 ise bir azaltip doner; 0 ise artana kadar (ya da sure dolana
 *   kadar) bekler.
 *   Girdi: r0 = semafor, r1 = sure. Cikti: r0 = 0 alindi, -1 alinamadi.
 *   Bozar: r1-r3, r12.
 */
        .section .text.os_sem_wait, "ax", %progbits
        .global os_sem_wait
        .type   os_sem_wait, %function
        .thumb_func
os_sem_wait:
        push    {r4, r5, r6, lr}
        mov     r4, r0
        mov     r5, r1
1:      cpsid   i
        ldr     r2, [r4, #SEM_COUNT]
        cbz     r2, 2f
        subs    r2, r2, #1
        str     r2, [r4, #SEM_COUNT]
        cpsie   i
        movs    r0, #0
        pop     {r4, r5, r6, pc}
2:      cbz     r5, 3f                  /* OS_NO_WAIT */
        mov     r0, r4
        mov     r1, r5
        bl      k_block
        cmp     r0, #0
        beq     1b                      /* uyandirildik: yeniden dene */
        mvn     r0, #0                  /* zaman asimi */
        pop     {r4, r5, r6, pc}
3:      cpsie   i
        mvn     r0, #0
        pop     {r4, r5, r6, pc}
        .size   os_sem_wait, . - os_sem_wait

/*
 * int os_sem_post(os_sem_t *s)
 *   Sayaci bir artirir ve bekleyenleri uyandirir. Kesme icinden cagrilabilir.
 *   Girdi: r0 = semafor. Cikti: r0 = 0; sayac ust sinirdaysa -1 (artmaz).
 *   Bozar: r1-r3, r12.
 */
        .section .text.os_sem_post, "ax", %progbits
        .global os_sem_post
        .type   os_sem_post, %function
        .thumb_func
os_sem_post:
        push    {r4, lr}
        cpsid   i
        ldr     r1, [r0, #SEM_COUNT]
        ldr     r2, [r0, #SEM_MAX]
        cmp     r1, r2
        bhs     1f
        adds    r1, r1, #1
        str     r1, [r0, #SEM_COUNT]
        bl      k_wake_all
        cpsie   i
        isb
        movs    r0, #0
        pop     {r4, pc}
1:      cpsie   i
        mvn     r0, #0
        pop     {r4, pc}
        .size   os_sem_post, . - os_sem_post

/* ======================================================================== */
/* Mesaj kuyrugu: 32 bitlik sozcuklerden olusan dairesel tampon             */
/*   { tampon adresi, kapasite, bas indeksi, eleman sayisi }                */
/* Alicilar kuyrugun adresinde, gondericiler (adres + QUEUE_CAP)'te bekler. */
/* ======================================================================== */

/*
 * void os_queue_init(os_queue_t *q, uint32_t *buf, uint32_t capacity)
 *   Girdi: r0 = kuyruk, r1 = tampon (capacity sozcuk), r2 = kapasite. Bozar: r3.
 */
        .section .text.os_queue_init, "ax", %progbits
        .global os_queue_init
        .type   os_queue_init, %function
        .thumb_func
os_queue_init:
        str     r1, [r0, #QUEUE_BUF]
        str     r2, [r0, #QUEUE_CAP]
        movs    r3, #0
        str     r3, [r0, #QUEUE_HEAD]
        str     r3, [r0, #QUEUE_COUNT]
        bx      lr
        .size   os_queue_init, . - os_queue_init

/*
 * int os_queue_send(os_queue_t *q, uint32_t msg, uint32_t timeout_ms)
 *   Kuyrugun sonuna bir sozcuk ekler; doluysa yer acilana kadar bekler.
 *   OS_NO_WAIT ile kesme icinden cagrilabilir.
 *   Girdi: r0 = kuyruk, r1 = mesaj, r2 = sure. Cikti: r0 = 0 eklendi, -1 dolu.
 *   Bozar: r1-r3, r12.
 */
        .section .text.os_queue_send, "ax", %progbits
        .global os_queue_send
        .type   os_queue_send, %function
        .thumb_func
os_queue_send:
        push    {r4, r5, r6, lr}
        mov     r4, r0
        mov     r5, r1
        mov     r6, r2
1:      cpsid   i
        ldr     r1, [r4, #QUEUE_COUNT]
        ldr     r2, [r4, #QUEUE_CAP]
        cmp     r1, r2
        bhs     2f
        /* yazilacak yer = (bas + sayi) mod kapasite */
        ldr     r3, [r4, #QUEUE_HEAD]
        add     r3, r3, r1
        cmp     r3, r2
        it      hs
        subhs   r3, r3, r2
        ldr     r0, [r4, #QUEUE_BUF]
        str     r5, [r0, r3, lsl #2]
        adds    r1, r1, #1
        str     r1, [r4, #QUEUE_COUNT]
        mov     r0, r4
        bl      k_wake_all              /* alicilari uyandir */
        cpsie   i
        isb
        movs    r0, #0
        pop     {r4, r5, r6, pc}
2:      cbz     r6, 3f                  /* OS_NO_WAIT */
        add     r0, r4, #QUEUE_CAP      /* gondericilerin bekleme adresi */
        mov     r1, r6
        bl      k_block
        cmp     r0, #0
        beq     1b
        mvn     r0, #0
        pop     {r4, r5, r6, pc}
3:      cpsie   i
        mvn     r0, #0
        pop     {r4, r5, r6, pc}
        .size   os_queue_send, . - os_queue_send

/*
 * int os_queue_recv(os_queue_t *q, uint32_t *out, uint32_t timeout_ms)
 *   Kuyrugun basindaki sozcugu alir; bossa mesaj gelene kadar bekler.
 *   Girdi: r0 = kuyruk, r1 = sonucun yazilacagi adres, r2 = sure.
 *   Cikti: r0 = 0 alindi (*out yazildi), -1 bos.
 *   Bozar: r1-r3, r12.
 */
        .section .text.os_queue_recv, "ax", %progbits
        .global os_queue_recv
        .type   os_queue_recv, %function
        .thumb_func
os_queue_recv:
        push    {r4, r5, r6, lr}
        mov     r4, r0
        mov     r5, r1
        mov     r6, r2
1:      cpsid   i
        ldr     r1, [r4, #QUEUE_COUNT]
        cbz     r1, 2f
        ldr     r3, [r4, #QUEUE_HEAD]
        ldr     r0, [r4, #QUEUE_BUF]
        ldr     r2, [r0, r3, lsl #2]
        str     r2, [r5]
        /* bas = (bas + 1) mod kapasite */
        adds    r3, r3, #1
        ldr     r2, [r4, #QUEUE_CAP]
        cmp     r3, r2
        it      hs
        movhs   r3, #0
        str     r3, [r4, #QUEUE_HEAD]
        subs    r1, r1, #1
        str     r1, [r4, #QUEUE_COUNT]
        add     r0, r4, #QUEUE_CAP
        bl      k_wake_all              /* gondericileri uyandir */
        cpsie   i
        isb
        movs    r0, #0
        pop     {r4, r5, r6, pc}
2:      cbz     r6, 3f                  /* OS_NO_WAIT */
        mov     r0, r4
        mov     r1, r6
        bl      k_block
        cmp     r0, #0
        beq     1b
        mvn     r0, #0
        pop     {r4, r5, r6, pc}
3:      cpsie   i
        mvn     r0, #0
        pop     {r4, r5, r6, pc}
        .size   os_queue_recv, . - os_queue_recv
