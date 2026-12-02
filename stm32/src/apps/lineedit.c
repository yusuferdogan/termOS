/*
 * lineedit.c — satir duzenleyici (bkz. lineedit.h)
 *
 * Cizim: her degisiklikten sonra satirin gorunen kismi bastan yazilir:
 *
 *   \r  ESC[<istem>C  <gorunen karakterler>  ESC[K  \r  ESC[<imlec sutunu>C
 *
 * Bir tus icin en fazla ~90 bayt; konsol bunu tek satirlik bir GPU yazmasina
 * cevirir. Ekranin son sutununa hic karakter yazilmaz (yazilsaydi konsol alt
 * satira gecerdi), bu yuzden genislik = 79 - istem.
 */
#include "lineedit.h"
#include "kernel_layout.h"

#define KEY_CTRL_A      0x01
#define KEY_CTRL_C      0x03
#define KEY_CTRL_E      0x05
#define KEY_CTRL_L      0x0C
#define KEY_CTRL_U      0x15
#define CHAR_FIRST      0x20    /* yazdirilabilir ASCII araligi */
#define CHAR_LAST       0x7E

static uint32_t str_copy(char *dst, const char *src)
{
    uint32_t n = 0;

    while (src[n] != '\0') {
        dst[n] = src[n];
        n++;
    }
    dst[n] = '\0';
    return n;
}

static int str_same(const char *a, const char *b)
{
    while (*a != '\0' && *a == *b) {
        a++;
        b++;
    }
    return *a == *b;
}

static void put(lineedit_t *le, const char *s, uint32_t n)
{
    le->out(le->ctx, s, n);
}

/* "\r" + n sutun saga: imleci satirin n. sutununa goturur. */
static void goto_col(lineedit_t *le, uint32_t col)
{
    char seq[8];
    uint32_t n = 0;

    seq[n++] = '\r';
    if (col > 0) {
        seq[n++] = 0x1B;
        seq[n++] = '[';
        if (col >= 10) {
            seq[n++] = (char)('0' + col / 10);
        }
        seq[n++] = (char)('0' + col % 10);
        seq[n++] = 'C';
    }
    put(le, seq, n);
}

void le_refresh(lineedit_t *le)
{
    char     vis[LE_SCREEN_COLS];
    uint32_t n;

    /* imlec gorunen pencerenin icinde kalsin */
    if (le->cur < le->view) {
        le->view = le->cur;
    } else if (le->cur > le->view + le->width) {
        le->view = le->cur - le->width;
    }
    if (le->len <= le->width) {
        le->view = 0;                   /* sigiyorsa kaydirma yok */
    } else if (le->view + le->width > le->len) {
        le->view = le->len - le->width;
    }
    n = le->len - le->view;
    if (n > le->width) {
        n = le->width;
    }
    for (uint32_t i = 0; i < n; i++) {
        vis[i] = le->buf[le->view + i];
    }
    if (le->view > 0 && n > 0) {
        vis[0] = '<';                   /* solda gorunmeyen karakter var */
    }
    if (le->view + n < le->len) {
        vis[n - 1] = '>';               /* sagda gorunmeyen karakter var */
    }
    goto_col(le, le->prompt_cols);
    put(le, vis, n);
    put(le, "\x1b[K", 3);
    goto_col(le, le->prompt_cols + le->cur - le->view);
}

void le_init(lineedit_t *le, le_out_fn out, void *ctx)
{
    le->out = out;
    le->ctx = ctx;
    le->hist_count = 0;
    le->hist_next = 0;
    le_begin(le, 0);
}

void le_begin(lineedit_t *le, uint32_t prompt_cols)
{
    if (prompt_cols > LE_SCREEN_COLS - 1 - LE_MIN_WIDTH) {
        prompt_cols = LE_SCREEN_COLS - 1 - LE_MIN_WIDTH;
    }
    le->prompt_cols = prompt_cols;
    le->width = LE_SCREEN_COLS - 1 - prompt_cols;
    le->len = 0;
    le->cur = 0;
    le->view = 0;
    le->buf[0] = '\0';
    le->hist_back = 0;
}

/* k komut gerideki girdi (1 = en son). */
static const char *hist_at(const lineedit_t *le, uint32_t back)
{
    return le->hist[(le->hist_next + LE_HISTORY - back) % LE_HISTORY];
}

static void hist_add(lineedit_t *le)
{
    if (le->len == 0 || (le->hist_count > 0 && str_same(hist_at(le, 1), le->buf))) {
        return;                         /* bos satir ve ayni komutun tekrari saklanmaz */
    }
    (void)str_copy(le->hist[le->hist_next], le->buf);
    le->hist_next = (le->hist_next + 1) % LE_HISTORY;
    if (le->hist_count < LE_HISTORY) {
        le->hist_count++;
    }
}

static void hist_show(lineedit_t *le, uint32_t back)
{
    if (le->hist_back == 0) {
        (void)str_copy(le->saved, le->buf);     /* yarim satiri sakla */
    }
    le->hist_back = back;
    le->len = str_copy(le->buf, back == 0 ? le->saved : hist_at(le, back));
    le->cur = le->len;
    le->view = 0;
}

int le_key(lineedit_t *le, uint8_t key)
{
    switch (key) {
    case KEY_ENTER:
        put(le, "\n", 1);
        hist_add(le);
        return LE_DONE;
    case KEY_CTRL_C:
        put(le, "^C\n", 3);
        le->len = 0;
        le->cur = 0;
        le->buf[0] = '\0';
        return LE_CANCEL;
    case KEY_CTRL_L:
        put(le, "\x1b[2J\x1b[H", 7);
        return LE_CLEAR;
    case KEY_CTRL_U:
        le->len = 0;
        le->cur = 0;
        break;
    case KEY_LEFT:
        if (le->cur > 0) {
            le->cur--;
        }
        break;
    case KEY_RIGHT:
        if (le->cur < le->len) {
            le->cur++;
        }
        break;
    case KEY_HOME:
    case KEY_CTRL_A:
        le->cur = 0;
        break;
    case KEY_END:
    case KEY_CTRL_E:
        le->cur = le->len;
        break;
    case KEY_BACKSPACE:
        if (le->cur == 0) {
            return LE_MORE;
        }
        le->cur--;
        /* fallthrough */
    case KEY_DELETE:
        if (le->cur >= le->len) {
            return LE_MORE;
        }
        for (uint32_t i = le->cur; i + 1 < le->len; i++) {
            le->buf[i] = le->buf[i + 1];
        }
        le->len--;
        break;
    case KEY_UP:
        if (le->hist_back >= le->hist_count) {
            return LE_MORE;
        }
        hist_show(le, le->hist_back + 1);
        break;
    case KEY_DOWN:
        if (le->hist_back == 0) {
            return LE_MORE;
        }
        hist_show(le, le->hist_back - 1);
        break;
    default:
        if (key < CHAR_FIRST || key > CHAR_LAST || le->len >= LE_LINE_MAX - 1) {
            return LE_MORE;             /* bilinmeyen tus ya da satir dolu */
        }
        for (uint32_t i = le->len; i > le->cur; i--) {
            le->buf[i] = le->buf[i - 1];
        }
        le->buf[le->cur++] = (char)key;
        le->len++;
        break;
    }
    le->buf[le->len] = '\0';
    le_refresh(le);
    return LE_MORE;
}
