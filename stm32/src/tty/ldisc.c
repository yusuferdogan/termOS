/*
 * ldisc.c — satir disiplini (bkz. ldisc.h)
 *
 * Tek tampon iki amacla kullanilir: kanonik kipte yazilmakta olan satir,
 * ham kipte henuz okunmamis tuslar. ready = 1 iken tampon "teslim edilmis"
 * sayilir: okuyucu hepsini alana kadar (rd == len) yeni tus KABUL EDILMEZ.
 * (Kartta tuslar bu sirada klavye kuyrugunda bekler; kaybolmaz.)
 */
#include "ldisc.h"

#define FIRST_PRINTABLE 0x20
#define LAST_PRINTABLE  0x7E

static void echo(ldisc_t *l, const char *s, uint32_t n)
{
    if (l->echo != 0) {
        l->echo(l->echo_ctx, s, n);
    }
}

void ldisc_init(ldisc_t *l, ldisc_echo_fn echo_fn, void *echo_ctx)
{
    l->echo = echo_fn;
    l->echo_ctx = echo_ctx;
    l->mode = TTY_MODE_CANON;
    l->len = 0;
    l->rd = 0;
    l->ready = 0;
}

int ldisc_set_mode(ldisc_t *l, uint32_t mode)
{
    if (mode != TTY_MODE_CANON && mode != TTY_MODE_RAW) {
        return -1;
    }
    l->mode = (uint8_t)mode;
    l->len = 0;
    l->rd = 0;
    l->ready = 0;
    return 0;
}

int ldisc_ready(const ldisc_t *l)
{
    return l->ready;
}

static void erase_chars(ldisc_t *l, uint32_t count)
{
    while (count-- > 0) {
        echo(l, "\b \b", 3);            /* geri git, bosluk yaz, yine geri git */
    }
}

static void deliver_line(ldisc_t *l)
{
    l->buf[l->len++] = '\n';
    l->ready = 1;
}

void ldisc_input(ldisc_t *l, uint8_t key)
{
    if (key == 0 || l->ready) {
        return;                         /* teslim edilen veri okunana kadar tus alinmaz */
    }
    if (l->mode == TTY_MODE_RAW) {
        l->buf[0] = (char)key;
        l->len = 1;
        l->rd = 0;
        l->ready = 1;
        return;
    }

    if (key == KEY_ENTER) {
        echo(l, "\n", 1);
        deliver_line(l);
    } else if (key == KEY_BACKSPACE || key == KEY_DEL) {
        if (l->len > 0) {
            l->len--;
            erase_chars(l, 1);
        }
    } else if (key == KEY_CTRL_U) {
        erase_chars(l, l->len);
        l->len = 0;
    } else if (key == KEY_CTRL_C) {
        echo(l, "^C\n", 3);
        l->len = 0;
        deliver_line(l);
    } else if (key >= FIRST_PRINTABLE && key <= LAST_PRINTABLE) {
        if (l->len < LDISC_LINE_MAX - 1) {      /* '\n' icin bir bayt ayrilir */
            l->buf[l->len++] = (char)key;
            echo(l, (const char *)&key, 1);
        }
    }
    /* digerleri (oklar, Tab, Esc ...) kanonik kipte yok sayilir */
}

uint32_t ldisc_read(ldisc_t *l, char *out, uint32_t n)
{
    uint32_t count = 0;

    if (!l->ready) {
        return 0;
    }
    while (count < n && l->rd < l->len) {
        out[count++] = l->buf[l->rd++];
    }
    if (l->rd == l->len) {              /* hepsi alindi: yeni satira hazir */
        l->len = 0;
        l->rd = 0;
        l->ready = 0;
    }
    return count;
}
