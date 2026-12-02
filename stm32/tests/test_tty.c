/*
 * test_tty.c — tty katmaninin PC'de calisan birim testleri
 *
 * Sinananlar: ansi.c (ayristirici), console.c (imlec, renk, satir sonu,
 * kaydirma) ve ldisc.c (satir disiplini). Ucu de donanimdan bagimsizdir;
 * console burada sahte bir 80x30 ekrana (asagidaki fake_*) yazar. Sahte ekran
 * FPGA'nin davranisini taklit eder: SCROLL acilan satiri son CLEAR'in rengiyle
 * doldurur, sinir disina yazma hata sayilir.
 *
 * Calistirma: stm32 klasorunde "make test". Her kontrol tutmazsa dosya/satir
 * yazilir; sonda "PASS" ya da "FAIL" ve cikis kodu 0 / 1.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "ansi.h"
#include "console.h"
#include "ldisc.h"

static int checks;
static int failures;

#define CHECK(cond) \
    do { checks++; if (!(cond)) { failures++; \
         printf("  FAIL %s:%d  %s\n", __FILE__, __LINE__, #cond); } } while (0)

/* ---------------------------------------------------------------- sahte ekran */
static char    scr_ch[CON_ROWS][CON_COLS];
static uint8_t scr_attr[CON_ROWS][CON_COLS];
static uint8_t scr_fill;                /* son clear'in rengi */
static int     cur_x, cur_y, cur_mode;
static int     n_write, n_clear, n_scroll, n_fill, n_cursor, n_bad;

static void fake_clear(uint8_t attr)
{
    n_clear++;
    scr_fill = attr;
    for (int y = 0; y < CON_ROWS; y++) {
        for (int x = 0; x < CON_COLS; x++) {
            scr_ch[y][x] = ' ';
            scr_attr[y][x] = attr;
        }
    }
}

static void fake_write(uint8_t x, uint8_t y, uint8_t attr, const char *buf, uint32_t len)
{
    n_write++;
    if (y >= CON_ROWS || x >= CON_COLS || len == 0 || x + len > CON_COLS) {
        n_bad++;
        return;
    }
    for (uint32_t i = 0; i < len; i++) {
        scr_ch[y][x + i] = buf[i];
        scr_attr[y][x + i] = attr;
    }
}

static void fake_scroll(uint8_t n)
{
    n_scroll++;
    if (n != 1) {
        n_bad++;
        return;
    }
    memmove(scr_ch[0], scr_ch[1], (CON_ROWS - 1) * CON_COLS);
    memmove(scr_attr[0], scr_attr[1], (CON_ROWS - 1) * CON_COLS);
    memset(scr_ch[CON_ROWS - 1], ' ', CON_COLS);
    memset(scr_attr[CON_ROWS - 1], scr_fill, CON_COLS);
}

static void fake_fill(uint8_t x, uint8_t y, uint8_t w, uint8_t h, uint8_t ch, uint8_t attr)
{
    n_fill++;
    if (w == 0 || h == 0 || x + w > CON_COLS || y + h > CON_ROWS) {
        n_bad++;
        return;
    }
    for (int j = y; j < y + h; j++) {
        for (int i = x; i < x + w; i++) {
            scr_ch[j][i] = (char)ch;
            scr_attr[j][i] = attr;
        }
    }
}

static void fake_cursor(uint8_t x, uint8_t y, uint8_t mode)
{
    n_cursor++;
    if (x >= CON_COLS || y >= CON_ROWS || mode > GPU_CURSOR_BLINK) {
        n_bad++;
    }
    cur_x = x;
    cur_y = y;
    cur_mode = mode;
}

static const con_ops_t fake_ops = { fake_write, fake_clear, fake_scroll, fake_fill, fake_cursor };
static console_t con;

static void con_reset(void)
{
    n_write = n_clear = n_scroll = n_fill = n_cursor = n_bad = 0;
    console_init(&con, &fake_ops);
}

static void put(const char *s)
{
    console_write(&con, s, (uint32_t)strlen(s));
}

/* Satirin basi beklenen yaziyla basliyor ve gerisi bosluk mu */
static int row_is(int y, const char *want)
{
    size_t n = strlen(want);

    if (memcmp(scr_ch[y], want, n) != 0) {
        return 0;
    }
    for (size_t x = n; x < CON_COLS; x++) {
        if (scr_ch[y][x] != ' ') {
            return 0;
        }
    }
    return 1;
}

#define WHITE_ON_BLACK  GPU_ATTR(COL_WHITE, COL_BLACK)

/* ---------------------------------------------------------------- ansi.c */
static ansi_event_t feed_str(ansi_t *a, const char *s)
{
    ansi_event_t ev = ANSI_NONE;

    while (*s != '\0') {
        ev = ansi_feed(a, (uint8_t)*s++);
    }
    return ev;                          /* son baytin olayi */
}

static void test_ansi(void)
{
    ansi_t a;

    printf("ansi\n");
    ansi_init(&a);
    CHECK(ansi_feed(&a, 'A') == ANSI_CHAR && a.ch == 'A');
    CHECK(ansi_feed(&a, '\n') == ANSI_CHAR && a.ch == '\n');
    CHECK(ansi_feed(&a, 0xDB) == ANSI_CHAR && a.ch == 0xDB);    /* CP437 blok */

    CHECK(ansi_feed(&a, 0x1B) == ANSI_NONE);
    CHECK(ansi_feed(&a, '[') == ANSI_NONE);
    CHECK(ansi_feed(&a, '3') == ANSI_NONE);
    CHECK(ansi_feed(&a, '1') == ANSI_NONE);
    CHECK(ansi_feed(&a, 'm') == ANSI_CSI);
    CHECK(a.final == 'm' && a.nparam == 1 && a.param[0] == 31 && a.priv == 0);
    CHECK(ansi_feed(&a, 'x') == ANSI_CHAR && a.ch == 'x');      /* dizi bitti */

    CHECK(feed_str(&a, "\x1b[5;10H") == ANSI_CSI);
    CHECK(a.final == 'H' && a.nparam == 2 && a.param[0] == 5 && a.param[1] == 10);
    CHECK(feed_str(&a, "\x1b[H") == ANSI_CSI);
    CHECK(a.final == 'H' && a.nparam == 0);
    CHECK(feed_str(&a, "\x1b[;7H") == ANSI_CSI);                /* ilk parametre bos */
    CHECK(a.nparam == 2 && a.param[0] == 0 && a.param[1] == 7);
    CHECK(feed_str(&a, "\x1b[3;H") == ANSI_CSI);                /* ikinci bos */
    CHECK(a.nparam == 2 && a.param[0] == 3 && a.param[1] == 0);
    CHECK(feed_str(&a, "\x1b[?25l") == ANSI_CSI);
    CHECK(a.final == 'l' && a.priv == 1 && a.param[0] == 25);
    CHECK(feed_str(&a, "\x1b[2J") == ANSI_CSI);
    CHECK(a.priv == 0 && a.param[0] == 2);                      /* priv onceki diziden kalmadi */

    /* fazla parametre: ilk ANSI_MAX_PARAMS tanesi tutulur, tasma olmaz */
    CHECK(feed_str(&a, "\x1b[1;2;3;4;5;6;7m") == ANSI_CSI);
    CHECK(a.nparam == ANSI_MAX_PARAMS && a.param[0] == 1 && a.param[3] == 4);
    /* 258 tane ';': parametre sayaci (8 bit) basa sarip eski yuvalara yazmamali */
    ansi_feed(&a, 0x1B);
    ansi_feed(&a, '[');
    for (int i = 0; i < 258; i++) {
        ansi_feed(&a, ';');
    }
    CHECK(feed_str(&a, "5m") == ANSI_CSI);
    CHECK(a.nparam == ANSI_MAX_PARAMS && a.param[0] == 0 && a.param[1] == 0 && a.param[2] == 0 && a.param[3] == 0);
    /* cok buyuk sayi kirpilir */
    CHECK(feed_str(&a, "\x1b[99999999999A") == ANSI_CSI);
    CHECK(a.param[0] == ANSI_PARAM_MAX);

    /* taninmayan "ESC x" yutulur; sonraki karakter normal */
    CHECK(feed_str(&a, "\x1b" "c") == ANSI_NONE);
    CHECK(ansi_feed(&a, 'y') == ANSI_CHAR && a.ch == 'y');
    /* yarim dizi icinde kontrol karakteri: dizi iptal, karakter islenir */
    CHECK(feed_str(&a, "\x1b[12\n") == ANSI_CHAR && a.ch == '\n');
    CHECK(ansi_feed(&a, 'm') == ANSI_CHAR && a.ch == 'm');
    /* yarim dizi icinde yeni ESC: yenisi gecerli */
    CHECK(feed_str(&a, "\x1b[12\x1b[7m") == ANSI_CSI);
    CHECK(a.nparam == 1 && a.param[0] == 7);
    /* ESC ESC [ */
    CHECK(feed_str(&a, "\x1b\x1b[1m") == ANSI_CSI && a.param[0] == 1);
}

/* ---------------------------------------------------------------- console.c */
static void test_console_basic(void)
{
    printf("console: yazi, satir sonu, imlec\n");
    con_reset();
    CHECK(n_clear == 1 && cur_x == 0 && cur_y == 0 && cur_mode == GPU_CURSOR_BLINK);

    put("merhaba");
    CHECK(row_is(0, "merhaba"));
    CHECK(scr_attr[0][0] == WHITE_ON_BLACK);
    CHECK(n_write == 1);                        /* 7 karakter tek write ile gitti */
    CHECK(cur_x == 7 && cur_y == 0);

    put("\ndunya");
    CHECK(row_is(1, "dunya") && cur_x == 5 && cur_y == 1);
    put("\rD");
    CHECK(row_is(1, "Dunya") && cur_x == 1);

    /* \b: sola; satir basinda ust satirin sonuna */
    put("\b\b");
    CHECK(cur_x == 79 && cur_y == 0);
    put("\b\n\b");
    CHECK(cur_x == 79 && cur_y == 0);

    /* \t: 8'in katlari */
    con_reset();
    put("a\tb");
    CHECK(scr_ch[0][0] == 'a' && scr_ch[0][8] == 'b' && cur_x == 9);
    put("\t\t");
    CHECK(cur_x == 24);
    put("\x1b[1;78H\t");
    CHECK(cur_x == 79);                         /* satirdan cikmaz */

    /* yok sayilan kontrol karakteri (zil) */
    con_reset();
    put("a\a" "b");
    CHECK(row_is(0, "ab"));
    CHECK(n_bad == 0);
}

static void test_console_wrap_scroll(void)
{
    char line[CON_COLS + 8];

    printf("console: satir tasmasi ve kaydirma\n");

    /* tam 80 karakter: imlec son sutunda bekler, satir atlamaz */
    con_reset();
    memset(line, 'x', CON_COLS);
    line[CON_COLS] = '\0';
    put(line);
    CHECK(scr_ch[0][79] == 'x' && scr_ch[1][0] == ' ');
    CHECK(cur_y == 0 && cur_x == 79);
    put("\n");                                  /* tek satir ilerler, bos satir olusmaz */
    CHECK(cur_y == 1 && cur_x == 0);
    put("y");
    CHECK(scr_ch[1][0] == 'y');

    /* 81. karakter alt satira gecer */
    con_reset();
    put(line);
    put("z");
    CHECK(scr_ch[1][0] == 'z' && cur_y == 1 && cur_x == 1);

    /* tek write icinde 200 karakter: 80 + 80 + 40 */
    con_reset();
    for (int i = 0; i < 200; i++) {
        char c = (char)('0' + i % 10);

        console_write(&con, &c, 1);
    }
    CHECK(scr_ch[0][79] == '9' && scr_ch[1][0] == '0' && scr_ch[2][39] == '9' && scr_ch[2][40] == ' ');
    CHECK(cur_y == 2 && cur_x == 40);

    /* 30 satir dolar; 31. satir kaydirir */
    con_reset();
    for (int i = 0; i < CON_ROWS; i++) {
        snprintf(line, sizeof line, "satir %d%s", i, i < CON_ROWS - 1 ? "\n" : "");
        put(line);
    }
    CHECK(n_scroll == 0 && row_is(0, "satir 0") && row_is(29, "satir 29"));
    put("\nyeni");
    CHECK(n_scroll == 1);
    CHECK(row_is(0, "satir 1") && row_is(28, "satir 29") && row_is(29, "yeni"));
    CHECK(cur_y == 29 && cur_x == 4);

    /* son satirda tasma da kaydirir */
    con_reset();
    put("\x1b[30;80H");
    put("ab");
    CHECK(n_scroll == 1 && scr_ch[28][79] == 'a' && scr_ch[29][0] == 'b');

    /* arka plan degismisse kaydirmayla acilan satir yeni renkle dolar */
    con_reset();
    put("\x1b[44m\x1b[30;1H\n");
    CHECK(n_scroll == 1);
    CHECK(scr_attr[29][0] == GPU_ATTR(COL_WHITE, COL_BLUE) && scr_attr[29][79] == GPU_ATTR(COL_WHITE, COL_BLUE));
    CHECK(n_bad == 0);
}

static void test_console_ansi(void)
{
    printf("console: ANSI dizileri\n");

    /* renkler: ANSI 31 = kirmizi -> bizde COL_RED (4); 34 = mavi -> COL_BLUE (1) */
    con_reset();
    put("\x1b[31mK\x1b[32mY\x1b[34mM\x1b[33mS\x1b[36mC\x1b[35mP\x1b[37mB\x1b[30mX");
    CHECK(scr_attr[0][0] == GPU_ATTR(COL_RED, COL_BLACK));
    CHECK(scr_attr[0][1] == GPU_ATTR(COL_GREEN, COL_BLACK));
    CHECK(scr_attr[0][2] == GPU_ATTR(COL_BLUE, COL_BLACK));
    CHECK(scr_attr[0][3] == GPU_ATTR(COL_YELLOW, COL_BLACK));
    CHECK(scr_attr[0][4] == GPU_ATTR(COL_CYAN, COL_BLACK));
    CHECK(scr_attr[0][5] == GPU_ATTR(COL_MAGENTA, COL_BLACK));
    CHECK(scr_attr[0][6] == GPU_ATTR(COL_WHITE, COL_BLACK));
    CHECK(scr_attr[0][7] == GPU_ATTR(COL_BLACK, COL_BLACK));
    CHECK(memcmp(scr_ch[0], "KYMSCPBX", 8) == 0);

    put("\x1b[0m\x1b[41;33ma\x1b[44mb\x1b[0mc\x1b[32m\x1b[md");
    CHECK(scr_attr[0][8] == GPU_ATTR(COL_YELLOW, COL_RED));
    CHECK(scr_attr[0][9] == GPU_ATTR(COL_YELLOW, COL_BLUE));    /* yazi rengi korunur */
    CHECK(scr_attr[0][10] == WHITE_ON_BLACK);
    CHECK(scr_attr[0][11] == WHITE_ON_BLACK);                   /* ESC[m = ESC[0m */
    put("\x1b[1m\x1b[4m\x1b[99me");                             /* desteklenmeyenler renk bozmaz */
    CHECK(scr_attr[0][12] == WHITE_ON_BLACK);

    /* imlec konumu: 1'den baslar, sinira kirpilir */
    con_reset();
    put("\x1b[5;10HX");
    CHECK(scr_ch[4][9] == 'X' && cur_y == 4 && cur_x == 10);
    put("\x1b[HY");
    CHECK(scr_ch[0][0] == 'Y');
    put("\x1b[99;999HZ");
    CHECK(scr_ch[29][79] == 'Z');
    put("\x1b[3HA");                            /* yalnizca satir: sutun 1 */
    CHECK(scr_ch[2][0] == 'A');
    put("\x1b[0;0HB");                          /* 0 = varsayilan (1) */
    CHECK(scr_ch[0][0] == 'B');

    /* goreli hareket */
    put("\x1b[10;10H\x1b[2A\x1b[3C*");
    CHECK(scr_ch[7][12] == '*');
    put("\x1b[10;10H\x1b[B\x1b[4D*");
    CHECK(scr_ch[10][5] == '*');
    put("\x1b[1;1H\x1b[9A\x1b[9D*");
    CHECK(scr_ch[0][0] == '*');
    put("\x1b[30;80H\x1b[9B\x1b[9C#");
    CHECK(scr_ch[29][79] == '#');

    /* temizleme: gecerli renkle, imlec basa */
    put("\x1b[42m\x1b[2J");
    CHECK(n_clear == 2 && cur_x == 0 && cur_y == 0);
    CHECK(scr_ch[4][9] == ' ' && scr_attr[4][9] == GPU_ATTR(COL_WHITE, COL_GREEN));
    put("\x1b[J");                              /* ESC[0J desteklenmiyor: bir sey yapmaz */
    CHECK(n_clear == 2);

    /* satir sonunu sil */
    con_reset();
    put("0123456789\x1b[1;5H\x1b[K");
    CHECK(row_is(0, "0123") && cur_x == 4);
    put("\x1b[2;1Habcdef\x1b[2;3H\x1b[41m\x1b[2K");
    CHECK(row_is(1, "") && scr_attr[1][0] == GPU_ATTR(COL_WHITE, COL_RED));

    /* imleci gizle / goster */
    con_reset();
    put("\x1b[?25l");
    CHECK(cur_mode == GPU_CURSOR_HIDDEN);
    put("a");
    CHECK(cur_mode == GPU_CURSOR_HIDDEN && cur_x == 1);
    put("\x1b[?25h");
    CHECK(cur_mode == GPU_CURSOR_BLINK);

    /* dizi iki write'a bolunmus */
    con_reset();
    put("\x1b[3");
    put("1mR");
    CHECK(row_is(0, "R") && scr_attr[0][0] == GPU_ATTR(COL_RED, COL_BLACK));
    CHECK(n_bad == 0);
}

/* Rastgele bayt akisi: ne gelirse gelsin ekran sinirlari asilmamali. */
static void test_console_fuzz(void)
{
    static const char *const pieces[] = {
        "\x1b[", "\x1b", ";", "?", "H", "J", "K", "m", "A", "B", "C", "D", "2", "25", "999",
        "\n", "\r", "\b", "\t", "h", "l", "30", "47",
        "\x1b[2J", "\x1b[K", "\x1b[2K", "\x1b[44m", "\x1b[0m", "\x1b[31;42m", "\x1b[12;40H",
        "\x1b[?25l", "\x1b[?25h", "\x1b[99B", "\x1b[99C",
    };
    char buf[64];

    printf("console: rastgele girdi\n");
    con_reset();
    srand(12345);
    for (int iter = 0; iter < 200000; iter++) {
        uint32_t len = 0;
        int r = rand() % 10;

        if (r < 6) {
            const char *p = pieces[(size_t)rand() % (sizeof pieces / sizeof pieces[0])];

            len = (uint32_t)strlen(p);
            memcpy(buf, p, len);
        } else {
            len = (uint32_t)(rand() % 40 + 1);
            for (uint32_t i = 0; i < len; i++) {
                buf[i] = (char)(rand() % 256);
            }
        }
        console_write(&con, buf, len);
        if (n_bad != 0 || con.y >= CON_ROWS || con.x > CON_COLS || con.run_len != 0) {
            break;
        }
    }
    CHECK(n_bad == 0);
    CHECK(con.y < CON_ROWS && con.x <= CON_COLS && con.run_len == 0);
    printf("  (%d write, %d scroll, %d clear, %d fill)\n", n_write, n_scroll, n_clear, n_fill);
    CHECK(n_scroll > 100 && n_clear > 10 && n_fill > 100);      /* yollar gercekten calisti */
}

/* ---------------------------------------------------------------- ldisc.c */
static char     echo_buf[1024];
static uint32_t echo_len;

static void fake_echo(void *ctx, const char *buf, uint32_t len)
{
    (void)ctx;
    if (echo_len + len < sizeof echo_buf) {
        memcpy(echo_buf + echo_len, buf, len);
        echo_len += len;
    }
    echo_buf[echo_len] = '\0';
}

static void keys(ldisc_t *l, const char *s)
{
    while (*s != '\0') {
        ldisc_input(l, (uint8_t)*s++);
    }
}

static void echo_reset(void)
{
    echo_len = 0;
    echo_buf[0] = '\0';
}

static void test_ldisc(void)
{
    ldisc_t  l;
    char     out[200];
    uint32_t n;

    printf("ldisc\n");
    ldisc_init(&l, fake_echo, 0);
    echo_reset();

    /* satir Enter'a kadar teslim edilmez; yanki aninda */
    keys(&l, "ls -l");
    CHECK(!ldisc_ready(&l));
    CHECK(ldisc_read(&l, out, sizeof out) == 0);
    CHECK(strcmp(echo_buf, "ls -l") == 0);
    ldisc_input(&l, KEY_ENTER);
    CHECK(ldisc_ready(&l));
    CHECK(strcmp(echo_buf, "ls -l\n") == 0);
    n = ldisc_read(&l, out, sizeof out);
    CHECK(n == 6 && memcmp(out, "ls -l\n", 6) == 0);
    CHECK(!ldisc_ready(&l));

    /* backspace: siler ve "\b \b" yankilar; bos satirda hicbir sey yapmaz */
    echo_reset();
    ldisc_input(&l, KEY_BACKSPACE);
    CHECK(echo_len == 0);
    keys(&l, "abx");
    ldisc_input(&l, KEY_BACKSPACE);
    keys(&l, "c");
    ldisc_input(&l, KEY_DEL);
    keys(&l, "c\n");
    CHECK(strcmp(echo_buf, "abx\b \bc\b \bc\n") == 0);
    n = ldisc_read(&l, out, sizeof out);
    CHECK(n == 4 && memcmp(out, "abc\n", 4) == 0);

    /* Ctrl+U: butun satir */
    echo_reset();
    keys(&l, "yanlis");
    ldisc_input(&l, KEY_CTRL_U);
    CHECK(echo_len == 6 + 6 * 3);
    keys(&l, "ok\n");
    n = ldisc_read(&l, out, sizeof out);
    CHECK(n == 3 && memcmp(out, "ok\n", 3) == 0);

    /* Ctrl+C: satir atilir, bos satir teslim edilir */
    echo_reset();
    keys(&l, "yarim");
    ldisc_input(&l, KEY_CTRL_C);
    CHECK(strcmp(echo_buf, "yarim^C\n") == 0);
    n = ldisc_read(&l, out, sizeof out);
    CHECK(n == 1 && out[0] == '\n');

    /* ozel tuslar kanonik kipte yok sayilir */
    echo_reset();
    ldisc_input(&l, KEY_UP);
    ldisc_input(&l, KEY_TAB);
    ldisc_input(&l, KEY_ESC);
    ldisc_input(&l, KEY_DELETE);
    ldisc_input(&l, 0);
    CHECK(echo_len == 0 && !ldisc_ready(&l));
    ldisc_input(&l, KEY_ENTER);
    n = ldisc_read(&l, out, sizeof out);
    CHECK(n == 1 && out[0] == '\n');

    /* tasma: en fazla LDISC_LINE_MAX - 1 karakter + '\n'; fazlasi yankilanmaz */
    echo_reset();
    for (int i = 0; i < 300; i++) {
        ldisc_input(&l, 'a');
    }
    CHECK(echo_len == LDISC_LINE_MAX - 1);
    ldisc_input(&l, KEY_ENTER);
    n = ldisc_read(&l, out, sizeof out);
    CHECK(n == LDISC_LINE_MAX && out[LDISC_LINE_MAX - 2] == 'a' && out[LDISC_LINE_MAX - 1] == '\n');

    /* kucuk tamponla parca parca okuma; satir bitene kadar yeni tus alinmaz */
    echo_reset();
    keys(&l, "abcdef\n");
    keys(&l, "ZZ");                             /* teslim edilmis satir okunmadan: reddedilir */
    CHECK(strcmp(echo_buf, "abcdef\n") == 0);
    n = ldisc_read(&l, out, 4);
    CHECK(n == 4 && memcmp(out, "abcd", 4) == 0 && ldisc_ready(&l));
    n = ldisc_read(&l, out, 4);
    CHECK(n == 3 && memcmp(out, "ef\n", 3) == 0 && !ldisc_ready(&l));
    keys(&l, "q\n");
    n = ldisc_read(&l, out, sizeof out);
    CHECK(n == 2 && memcmp(out, "q\n", 2) == 0);

    /* ham kip: her tus aninda, yankisiz, ozel tuslar dahil */
    echo_reset();
    CHECK(ldisc_set_mode(&l, TTY_MODE_RAW) == 0);
    ldisc_input(&l, 'x');
    CHECK(ldisc_ready(&l) && echo_len == 0);
    n = ldisc_read(&l, out, sizeof out);
    CHECK(n == 1 && out[0] == 'x' && !ldisc_ready(&l));
    ldisc_input(&l, KEY_UP);
    n = ldisc_read(&l, out, sizeof out);
    CHECK(n == 1 && (uint8_t)out[0] == KEY_UP);
    ldisc_input(&l, KEY_CTRL_C);
    n = ldisc_read(&l, out, sizeof out);
    CHECK(n == 1 && out[0] == KEY_CTRL_C && echo_len == 0);
    ldisc_input(&l, KEY_ENTER);
    n = ldisc_read(&l, out, sizeof out);
    CHECK(n == 1 && out[0] == '\n');

    /* kip degisince yarim satir atilir; gecersiz kip reddedilir */
    CHECK(ldisc_set_mode(&l, TTY_MODE_CANON) == 0);
    keys(&l, "yarim");
    CHECK(ldisc_set_mode(&l, TTY_MODE_RAW) == 0);
    CHECK(!ldisc_ready(&l));
    CHECK(ldisc_set_mode(&l, 7) == -1);
    CHECK(l.mode == TTY_MODE_RAW);
}

/* Satir disiplininin yankisi konsola baglaninca ekranda dogru gorunuyor mu */
static void echo_to_console(void *ctx, const char *buf, uint32_t len)
{
    console_write((console_t *)ctx, buf, len);
}

static void test_ldisc_on_console(void)
{
    ldisc_t l;
    char    line[100];

    printf("ldisc + console\n");
    con_reset();
    ldisc_init(&l, echo_to_console, &con);
    put("$ ");
    keys(&l, "helo");
    ldisc_input(&l, KEY_BACKSPACE);
    keys(&l, "lo");
    CHECK(row_is(0, "$ hello") && cur_x == 7);
    ldisc_input(&l, KEY_CTRL_U);
    CHECK(row_is(0, "$") && cur_x == 2);

    /* iki satira tasan girdi, backspace ile ust satira geri donebilmeli */
    memset(line, 'w', 90);
    line[90] = '\0';
    keys(&l, line);
    CHECK(scr_ch[0][79] == 'w' && scr_ch[1][11] == 'w' && scr_ch[1][12] == ' ' && cur_y == 1);
    for (int i = 0; i < 20; i++) {
        ldisc_input(&l, KEY_BACKSPACE);
    }
    CHECK(cur_y == 0 && cur_x == 72 && scr_ch[0][71] == 'w' && scr_ch[0][72] == ' ' && row_is(1, ""));
    CHECK(n_bad == 0);
}

int main(void)
{
    test_ansi();
    test_console_basic();
    test_console_wrap_scroll();
    test_console_ansi();
    test_console_fuzz();
    test_ldisc();
    test_ldisc_on_console();
    printf("%d kontrol, %d hata\n%s: test_tty\n", checks, failures, failures == 0 ? "PASS" : "FAIL");
    return failures == 0 ? 0 : 1;
}
