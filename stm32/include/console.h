/*
 * console.h — metin konsolu (donanimdan bagimsiz; PC'de sinanir)
 *
 * Bayt akisini alir; imleci, rengi, satir sonunu ve kaydirmayi yonetir ve
 * sonucu bes temel ekran islemine cevirir (con_ops_t). Kartta bu islemler GPU
 * surucusune baglanir (tty.c); PC testinde sahte bir 80x30 ekrana.
 *
 * Desteklenenler:
 *   \n (satir basi + alt satir), \r, \b (satir basindaysa ust satirin sonuna),
 *   \t (8'in katina), satir sonunda otomatik alt satira gecme, ekran dolunca
 *   kaydirma.
 *   ESC[2J temizle          ESC[H, ESC[r;cH imleci tasi (1'den baslar)
 *   ESC[K  satir sonunu sil (ESC[2K butun satir)
 *   ESC[nA/B/C/D imleci n kadar yukari/asagi/saga/sola
 *   ESC[0m rengi sifirla    ESC[30..37m yazi rengi    ESC[40..47m arka plan
 *   ESC[?25l / ESC[?25h imleci gizle / goster
 */
#ifndef CONSOLE_H
#define CONSOLE_H

#include <stdint.h>
#include "ansi.h"
#include "kernel_layout.h"

#define CON_COLS        GPU_COLS
#define CON_ROWS        GPU_ROWS
#define CON_TAB         8
#define CON_ATTR_DEFAULT GPU_ATTR(COL_WHITE, COL_BLACK)

typedef struct {
    void (*write)(uint8_t x, uint8_t y, uint8_t attr, const char *buf, uint32_t len);
    void (*clear)(uint8_t attr);        /* butun ekran; kaydirmanin dolgu rengini de belirler */
    void (*scroll)(uint8_t n);          /* n satir yukari; acilan satirlar dolgu rengiyle bos */
    void (*fill)(uint8_t x, uint8_t y, uint8_t w, uint8_t h, uint8_t ch, uint8_t attr);
    void (*cursor)(uint8_t x, uint8_t y, uint8_t mode);     /* GPU_CURSOR_* */
} con_ops_t;

typedef struct {
    const con_ops_t *ops;
    ansi_t   ansi;
    uint8_t  x;                 /* 0..CON_COLS; CON_COLS = "satir doldu, siradaki karakter alta gecer" */
    uint8_t  y;                 /* 0..CON_ROWS - 1 */
    uint8_t  attr;              /* gecerli renk */
    uint8_t  fill_attr;         /* son temizlemenin rengi (kaydirma bununla doldurur) */
    uint8_t  cursor_on;
    uint8_t  run_x;             /* biriken yazinin basladigi sutun */
    uint8_t  run_len;
    char     run[CON_COLS];     /* henuz ekrana gonderilmemis karakterler (tek satir) */
} console_t;

void console_init(console_t *c, const con_ops_t *ops);     /* ekrani temizler */
void console_write(console_t *c, const char *buf, uint32_t len);

#endif /* CONSOLE_H */
