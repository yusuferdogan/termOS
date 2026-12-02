/*
 * syscall.S — sistem cagrisi sarmalayicilari (kullanici tarafi)
 *
 * Her sarmalayici iki komuttur: "svc #n" cekirdege girer (kernel/svc.S),
 * sonuc R0'da doner. Argumanlar AAPCS geregi zaten R0-R3'tedir; C tarafi
 * bunlari siradan fonksiyon gibi cagirir (prototipler: include/syscall.h).
 * Ayricaliksiz kodun cekirdege girebildigi TEK yol budur.
 *
 * Hepsi: Bozar r0-r3, r12. Yalnizca gorevden cagrilir (kesme icinden degil).
 */

#include "kernel_layout.h"

        .syntax unified
        .cpu    cortex-m4
        .thumb

        .macro  SYSCALL name, number
        .section .text.\name, "ax", %progbits
        .global \name
        .type   \name, %function
        .thumb_func
\name:
        svc     #\number
        bx      lr
        .size   \name, . - \name
        .endm

        SYSCALL sys_sleep,     SYS_SLEEP
        SYSCALL sys_yield,     SYS_YIELD
        SYSCALL sys_getpid,    SYS_GETPID
        SYSCALL sys_open,      SYS_OPEN
        SYSCALL sys_close,     SYS_CLOSE
        SYSCALL sys_read,      SYS_READ
        SYSCALL sys_write,     SYS_WRITE
        SYSCALL sys_tty_mode,  SYS_TTY_MODE
        SYSCALL sys_uptime_ms, SYS_UPTIME_MS

/* void sys_exit(void) — donmez. Kullanici gorevinin giris fonksiyonu donerse
 * de buraya gelinir (os_task_create LR'ye bu adresi koyar). */
        .section .text.sys_exit, "ax", %progbits
        .global sys_exit
        .type   sys_exit, %function
        .thumb_func
sys_exit:
        svc     #SYS_EXIT
1:      b       1b
        .size   sys_exit, . - sys_exit
