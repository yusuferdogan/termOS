/*
 * tty.h — konsol aygiti (tty/tty.c): ekran cikisi + klavye girisi
 *
 * Cekirdek gorevleri bu fonksiyonlari dogrudan cagirir. Uygulamalar
 * (ayricaliksiz) cagiramaz; onlar sys_write / sys_read / sys_tty_mode kullanir
 * (syscall.h); o cagrilar VFS ve /dev/tty uzerinden buraya gelir.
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
int  tty_poll(uint32_t timeout_ms);             /* 1: tty_read beklemeden doner; 0: sure doldu */

/* ST-LINK ile okunabilen sayaclar */
extern volatile uint32_t tty_stat_keys;         /* satir disiplinine verilen tus sayisi */
extern volatile uint32_t tty_stat_out;          /* konsola yazilan bayt sayisi */

#endif /* TTY_H */
