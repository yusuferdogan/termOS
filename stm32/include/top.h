/*
 * top.h — canli gorev listesi (apps/top.c)
 */
#ifndef TOP_H
#define TOP_H

#include <stdint.h>

#define TOP_PERIOD_MS   1000u   /* tus gelmezse bu aralikla yenilenir */
#define TOP_BAR_WIDTH   20u     /* %100 = bu kadar '#' */

/* Tam ekran calisir; q / Esc / Ctrl+C ile cikar ve ekrani temizler.
 * 0 doner; /proc/tasks okunamazsa negatif hata kodu (ekrana dokunmadan). */
int top_main(void);

#endif /* TOP_H */
