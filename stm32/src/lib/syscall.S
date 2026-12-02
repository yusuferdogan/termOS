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

        SYSCALL sys_sleep,     SYSNO_SLEEP
        SYSCALL sys_yield,     SYSNO_YIELD
        SYSCALL sys_getpid,    SYSNO_GETPID
        SYSCALL sys_open,      SYSNO_OPEN
        SYSCALL sys_close,     SYSNO_CLOSE
        SYSCALL sys_read,      SYSNO_READ
        SYSCALL sys_write,     SYSNO_WRITE
        SYSCALL sys_lseek,     SYSNO_LSEEK
        SYSCALL sys_mkdir,     SYSNO_MKDIR
        SYSCALL sys_unlink,    SYSNO_UNLINK
        SYSCALL sys_rename,    SYSNO_RENAME
        SYSCALL sys_stat,      SYSNO_STAT
        SYSCALL sys_readdir,   SYSNO_READDIR
        SYSCALL sys_chdir,     SYSNO_CHDIR
        SYSCALL sys_getcwd,    SYSNO_GETCWD
        SYSCALL sys_sync,      SYSNO_SYNC
        SYSCALL sys_tty_mode,  SYSNO_TTY_MODE
        SYSCALL sys_uptime_ms, SYSNO_UPTIME_MS
        SYSCALL sys_reboot,    SYSNO_REBOOT
        SYSCALL sys_panic,     SYSNO_PANIC
        SYSCALL sys_poll,      SYSNO_POLL

/* void sys_exit(void) — donmez. Kullanici gorevinin giris fonksiyonu donerse
 * de buraya gelinir (os_task_create LR'ye bu adresi koyar). */
        .section .text.sys_exit, "ax", %progbits
        .global sys_exit
        .type   sys_exit, %function
        .thumb_func
sys_exit:
        svc     #SYSNO_EXIT
1:      b       1b
        .size   sys_exit, . - sys_exit
