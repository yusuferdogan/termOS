/*
 * ldisc.h — satir disiplini (donanimdan bagimsiz; PC'de sinanir)
 *
 * Klavyeden gelen tuslarla okuyan uygulama arasindaki katman.
 *
 * Kanonik kip (TTY_MODE_CANON): tuslar bir satir tamponunda toplanir, ekrana
 *   yankilanir; uygulama satiri ancak Enter'a basilinca gorur ('\n' dahil).
 *     Backspace  son karakteri siler
 *     Ctrl+U     butun satiri siler
 *     Ctrl+C     satiri atar, "^C" yazar, bos bir satir teslim eder
 *     oklar, Tab, Esc ve diger ozel tuslar yok sayilir
 *   Satir LDISC_LINE_MAX - 1 karakteri gecemez; fazlasi alinmaz.
 * Ham kip (TTY_MODE_RAW): her tus oldugu gibi, aninda, yankisiz teslim edilir
 *   (oklar ve Ctrl kodlari dahil; KEY_* kernel_layout.h'de).
 *
 * Yanki, verilen geri cagirma fonksiyonuyla yapilir (kartta tty_write).
 */
#ifndef LDISC_H
#define LDISC_H

#include <stdint.h>
#include "kernel_layout.h"

#define LDISC_LINE_MAX  128     /* sondaki '\n' dahil */
#define KEY_CTRL_C      0x03
#define KEY_CTRL_U      0x15
#define KEY_DEL         0x7F

typedef void (*ldisc_echo_fn)(void *ctx, const char *buf, uint32_t len);

typedef struct {
    ldisc_echo_fn echo;
    void    *echo_ctx;
    uint8_t  mode;              /* TTY_MODE_* */
    uint8_t  len;               /* tampondaki bayt sayisi */
    uint8_t  rd;                /* okuyucunun aldigi bayt sayisi */
    uint8_t  ready;             /* tampon okunabilir mi (kanonik: satir tamamlandi) */
    char     buf[LDISC_LINE_MAX];
} ldisc_t;

void     ldisc_init(ldisc_t *l, ldisc_echo_fn echo, void *echo_ctx);
int      ldisc_set_mode(ldisc_t *l, uint32_t mode);     /* 0 ya da -1; tamponu bosaltir */
void     ldisc_input(ldisc_t *l, uint8_t key);          /* klavyeden bir tus */
int      ldisc_ready(const ldisc_t *l);                 /* okunacak veri var mi */
uint32_t ldisc_read(ldisc_t *l, char *out, uint32_t n); /* en fazla n bayt alir */

#endif /* LDISC_H */
