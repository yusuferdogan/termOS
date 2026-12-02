/*
 * lineedit.h — satir duzenleyici (apps/lineedit.c; donanimdan bagimsiz, PC'de sinanir)
 *
 * Shell satirini bununla okur. tty ham kipte olmalidir: her tus le_key'e
 * verilir, duzenleyici ekrani ANSI dizileriyle kendisi gunceller.
 *
 *   yazdirilabilir karakter  imlecin oldugu yere eklenir
 *   Sol / Sag, Home / End    imleci tasir (Ctrl+A / Ctrl+E de olur)
 *   Backspace, Delete        imlecin solundaki / altindaki karakteri siler
 *   Yukari / Asagi           gecmisteki onceki / sonraki komut (LE_HISTORY adet)
 *   Ctrl+U                   satiri bosaltir
 *   Ctrl+C                   satiri atar ("^C")
 *   Ctrl+L                   ekrani temizler; satir korunur
 *   Enter                    satiri teslim eder
 *
 * Satir tek ekran satirinda gosterilir. Sigmayacak kadar uzunsa yatay kayar;
 * gorunmeyen kisim oldugunu '<' ve '>' isaretleri gosterir.
 */
#ifndef LINEEDIT_H
#define LINEEDIT_H

#include <stdint.h>

#define LE_LINE_MAX     128     /* sondaki 0 dahil: en fazla 127 karakter */
#define LE_HISTORY      8
#define LE_SCREEN_COLS  80
#define LE_MIN_WIDTH    8       /* istem ne kadar uzun olursa olsun en az bu kadar sutun */

/* le_key donusleri */
#define LE_MORE         0       /* satir surmekte */
#define LE_DONE         1       /* Enter: satir le->buf'ta (0 ile biter) */
#define LE_CANCEL       2       /* Ctrl+C: satir atildi */
#define LE_CLEAR        3       /* Ctrl+L: ekran silindi; cagiran istemi basip le_refresh cagirir */

typedef void (*le_out_fn)(void *ctx, const char *buf, uint32_t len);

typedef struct {
    char     buf[LE_LINE_MAX];
    uint32_t len;
    uint32_t cur;               /* imlecin buf icindeki yeri (0..len) */
    uint32_t view;              /* ekranda gorunen ilk karakter */
    uint32_t prompt_cols;       /* istemin kapladigi sutun sayisi */
    uint32_t width;             /* satira ayrilan sutun sayisi */

    char     hist[LE_HISTORY][LE_LINE_MAX];
    uint32_t hist_count;        /* dolu girdi sayisi */
    uint32_t hist_next;         /* siradaki komutun yazilacagi yer (dairesel) */
    uint32_t hist_back;         /* 0: yeni satir duzenleniyor; k: k komut geride */
    char     saved[LE_LINE_MAX];        /* gecmise bakarken yarim birakilan satir */

    le_out_fn out;
    void     *ctx;
} lineedit_t;

void le_init(lineedit_t *le, le_out_fn out, void *ctx);
/* Yeni, bos bir satira baslar. Istem cagiran tarafindan basilmis olmalidir. */
void le_begin(lineedit_t *le, uint32_t prompt_cols);
int  le_key(lineedit_t *le, uint8_t key);
/* Satiri yeniden cizer (imlec istemin hemen sonunda dururken cagirilir). */
void le_refresh(lineedit_t *le);

#endif /* LINEEDIT_H */
