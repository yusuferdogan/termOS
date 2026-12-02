/*
 * console.c — metin konsolu (bkz. console.h)
 *
 * Hiz icin yazdirilabilir karakterler tek tek gonderilmez: ayni satirda art
 * arda gelenler c->run'da biriktirilir ve imlec ya da renk degismeden hemen
 * once tek bir write ile ekrana gonderilir (flush_run). SPI'da karakter basina
 * 5 bayt yerine satir basina 5 + n bayt gider.
 */
#include "console.h"

#define ANSI_FG_FIRST   30
#define ANSI_FG_LAST    37
#define ANSI_BG_FIRST   40
#define ANSI_BG_LAST    47
#define ANSI_CURSOR_PARAM 25
#define FIRST_PRINTABLE 0x20

/* ANSI renk numarasi (bit 0 kirmizi, bit 1 yesil, bit 2 mavi) ->
 * bizim renk bitlerimiz (bit 2 kirmizi, bit 1 yesil, bit 0 mavi) */
static uint8_t ansi_to_color(uint32_t n)
{
    return (uint8_t)(((n & 1u) << 2) | (n & 2u) | ((n & 4u) >> 2));
}

static void flush_run(console_t *c)
{
    if (c->run_len > 0) {
        c->ops->write(c->run_x, c->y, c->attr, c->run, c->run_len);
        c->run_len = 0;
    }
}

/* Alt satira gec; ekranin sonundaysa bir satir kaydir. Sutun degismez. */
static void line_feed(console_t *c)
{
    flush_run(c);
    if (c->y + 1 < CON_ROWS) {
        c->y++;
        return;
    }
    c->ops->scroll(1);
    if (c->attr != c->fill_attr) {      /* yeni satir gecerli arka planla acilsin */
        c->ops->fill(0, CON_ROWS - 1, CON_COLS, 1, ' ', c->attr);
    }
}

static void put_printable(console_t *c, uint8_t ch)
{
    if (c->x >= CON_COLS) {             /* onceki karakter satiri doldurmustu */
        line_feed(c);
        c->x = 0;
    }
    if (c->run_len == 0) {
        c->run_x = c->x;
    }
    c->run[c->run_len++] = (char)ch;
    c->x++;
}

static void put_control(console_t *c, uint8_t ch)
{
    flush_run(c);
    switch (ch) {
    case '\n':
        line_feed(c);
        c->x = 0;
        break;
    case '\r':
        c->x = 0;
        break;
    case '\b':
        if (c->x > 0) {
            c->x--;
        } else if (c->y > 0) {          /* satir basinda: ust satirin son sutunu */
            c->y--;
            c->x = CON_COLS - 1;
        }
        break;
    case '\t':
        c->x = (uint8_t)((c->x / CON_TAB + 1) * CON_TAB);
        if (c->x > CON_COLS - 1) {
            c->x = CON_COLS - 1;
        }
        break;
    default:
        break;                          /* diger kontrol karakterleri yok sayilir */
    }
}

/* Parametre yazilmamissa (0) varsayilani kullan. */
static uint32_t param_or(const ansi_t *a, uint32_t index, uint32_t dflt)
{
    if (index < a->nparam && a->param[index] != 0) {
        return a->param[index];
    }
    return dflt;
}

static uint8_t column_now(const console_t *c)
{
    return (uint8_t)(c->x < CON_COLS ? c->x : CON_COLS - 1);
}

static void set_colors(console_t *c)
{
    const ansi_t *a = &c->ansi;

    if (a->nparam == 0) {               /* "ESC[m" = "ESC[0m" */
        c->attr = CON_ATTR_DEFAULT;
        return;
    }
    for (uint32_t i = 0; i < a->nparam; i++) {
        uint32_t p = a->param[i];

        if (p == 0) {
            c->attr = CON_ATTR_DEFAULT;
        } else if (p >= ANSI_FG_FIRST && p <= ANSI_FG_LAST) {
            c->attr = (uint8_t)((c->attr & 0xF0u) | ansi_to_color(p - ANSI_FG_FIRST));
        } else if (p >= ANSI_BG_FIRST && p <= ANSI_BG_LAST) {
            c->attr = (uint8_t)((c->attr & 0x0Fu) | (ansi_to_color(p - ANSI_BG_FIRST) << 4));
        }
    }
}

static void do_csi(console_t *c)
{
    const ansi_t *a = &c->ansi;
    uint32_t n;

    flush_run(c);
    if (a->priv) {
        if (a->nparam >= 1 && a->param[0] == ANSI_CURSOR_PARAM) {
            if (a->final == 'h') {
                c->cursor_on = 1;
            } else if (a->final == 'l') {
                c->cursor_on = 0;
            }
        }
        return;
    }
    switch (a->final) {
    case 'J':
        if (param_or(a, 0, 0) == 2) {
            c->ops->clear(c->attr);
            c->fill_attr = c->attr;
            c->x = 0;
            c->y = 0;
        }
        break;
    case 'H':
    case 'f':
        n = param_or(a, 0, 1);
        c->y = (uint8_t)((n > CON_ROWS ? CON_ROWS : n) - 1);
        n = param_or(a, 1, 1);
        c->x = (uint8_t)((n > CON_COLS ? CON_COLS : n) - 1);
        break;
    case 'K':
        n = param_or(a, 0, 0);
        if (n == 0 && c->x < CON_COLS) {
            c->ops->fill(c->x, c->y, (uint8_t)(CON_COLS - c->x), 1, ' ', c->attr);
        } else if (n == 2) {
            c->ops->fill(0, c->y, CON_COLS, 1, ' ', c->attr);
        }
        break;
    case 'A':
        n = param_or(a, 0, 1);
        c->x = column_now(c);
        c->y = (uint8_t)(n > c->y ? 0 : c->y - n);
        break;
    case 'B':
        n = param_or(a, 0, 1);
        c->x = column_now(c);
        c->y = (uint8_t)(c->y + n > CON_ROWS - 1 ? CON_ROWS - 1 : c->y + n);
        break;
    case 'C':
        n = param_or(a, 0, 1);
        c->x = column_now(c);
        c->x = (uint8_t)(c->x + n > CON_COLS - 1 ? CON_COLS - 1 : c->x + n);
        break;
    case 'D':
        n = param_or(a, 0, 1);
        c->x = column_now(c);
        c->x = (uint8_t)(n > c->x ? 0 : c->x - n);
        break;
    case 'm':
        set_colors(c);
        break;
    default:
        break;                          /* desteklenmeyen dizi: yok say */
    }
}

void console_init(console_t *c, const con_ops_t *ops)
{
    c->ops = ops;
    ansi_init(&c->ansi);
    c->x = 0;
    c->y = 0;
    c->attr = CON_ATTR_DEFAULT;
    c->fill_attr = CON_ATTR_DEFAULT;
    c->cursor_on = 1;
    c->run_x = 0;
    c->run_len = 0;
    ops->clear(c->attr);
    ops->cursor(0, 0, GPU_CURSOR_BLINK);
}

void console_write(console_t *c, const char *buf, uint32_t len)
{
    for (uint32_t i = 0; i < len; i++) {
        switch (ansi_feed(&c->ansi, (uint8_t)buf[i])) {
        case ANSI_CHAR:
            if (c->ansi.ch >= FIRST_PRINTABLE) {
                put_printable(c, c->ansi.ch);
            } else {
                put_control(c, c->ansi.ch);
            }
            break;
        case ANSI_CSI:
            do_csi(c);
            break;
        default:
            break;
        }
    }
    flush_run(c);
    c->ops->cursor(column_now(c), c->y, c->cursor_on ? GPU_CURSOR_BLINK : GPU_CURSOR_HIDDEN);
}
