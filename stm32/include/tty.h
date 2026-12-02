/*
 * tty.h — konsol aygiti (tty/tty.c): ekran cikisi + klavye girisi
 *
 * Cekirdek gorevleri bu fonksiyonlari dogrudan cagirir. Uygulamalar
 * (ayricaliksiz) cagiramaz; onlar sys_write / sys_read / sys_tty_mode kullanir
 * (syscall.h), cekirdek o cagrilari buradaki k_sys_* fonksiyonlarina yollar.
 */
#ifndef TTY_H
#define TTY_H

#include <stdint.h>
#include "kernel_layout.h"

void tty_init(void);                            /* os_init ve gpu_init'ten sonra; ekrani temizler */
int  tty_write(const char *buf, uint32_t n);    /* n doner; ANSI dizileri yorumlanir */
void tty_puts(const char *str);                 /* 0 ile biten yazi */
int  tty_read(char *buf, uint32_t n);           /* veri gelene kadar bekler; okunan bayt sayisi */
int  tty_set_mode(uint32_t mode);               /* TTY_MODE_*; 0 ya da -E_INVAL */

/* ST-LINK ile okunabilen sayaclar */
extern volatile uint32_t tty_stat_keys;         /* satir disiplinine verilen tus sayisi */
extern volatile uint32_t tty_stat_out;          /* konsola yazilan bayt sayisi */

/* Sistem cagrisi govdeleri (kernel/svc.S tablosundan cagrilir) */
int  k_sys_write(uint32_t fd, const char *buf, uint32_t n);
int  k_sys_read(uint32_t fd, char *buf, uint32_t n);
int  k_sys_tty_mode(uint32_t mode);

#endif /* TTY_H */
