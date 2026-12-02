/*
 * main.c — Asama 6 demosu: cekirdek uzerinde gorevler + klavyeden yazi
 *
 * main yalnizca donanimi ve cekirdegi kurar, sabit ekrani cizer, gorevleri
 * olusturur ve os_start ile islemciyi zamanlayiciya birakir (geri donmez).
 *
 * Gorevler:
 *   saat     sol ustte calisma suresi; saniyede bir gorev tablosu, mesgul
 *            sayaclari ve SPI denetimi
 *   cubuk    dort satirda farkli hizlarda donen cubuk; mavi LED'i 0,5 sn'de bir degistirir
 *   klavye   (drivers/kbd.S) FPGA'dan scancode okur, karaktere cevirir; klavye yokken
 *            PC'den ST-LINK ile gonderilen karakterleri de alir (tools/termkey.py)
 *   yazi     klavyeden gelen karakterleri ekranin altindaki alana yazar
 *   ktest    cekirdek oz-testi; bitince hic uyumayan iki "mesgul" gorev birakir
 *
 * LED'ler:  mavi yanip sonuyor = cubuk gorevi calisiyor
 *           yesil = FPGA cevap verdi, kirmizi = vermedi
 *           turuncu = 8 MHz kristal baslamadi (16 MHz ic saat)
 *           dordu birden sabit = beklenmeyen istisna
 *
 * Bu dosya gecicidir; shell geldiginde yerini /etc/rc ve uygulamalar alacak.
 */
#include <stdint.h>
#include "drivers.h"
#include "fmt.h"
#include "kernel.h"

#define ATTR_NORMAL  GPU_ATTR(COL_WHITE,  COL_BLACK)
#define ATTR_TITLE   GPU_ATTR(COL_WHITE,  COL_BLUE)
#define ATTR_LABEL   GPU_ATTR(COL_CYAN,   COL_BLACK)
#define ATTR_VALUE   GPU_ATTR(COL_YELLOW, COL_BLACK)
#define ATTR_BAD     GPU_ATTR(COL_WHITE,  COL_RED)
#define ATTR_SPIN    GPU_ATTR(COL_GREEN,  COL_BLACK)

#define CORE_HZ_FULL    168000000u
#define TASK_STACK      1024

#define ROW_TITLE       0
#define ROW_HEAD        2
#define ROW_SPIN        4
#define SPIN_COUNT      4
#define ROW_BUSY        9
#define ROW_SPI         11
#define ROW_FAULT       12
#define ROW_TABLE_HEAD  14
#define ROW_TABLE       15
#define COL_VALUE_X     20
#define TABLE_WIDTH     42

#define ROW_KBD         24      /* klavye durum satiri */
#define ROW_TYPE        25      /* yazi alaninin ilk satiri */
#define TYPE_X          2
#define TYPE_W          76
#define TYPE_H          4
#define KBD_RAW_X       24      /* son scancode'larin yazildigi sutun */
#define KBD_KEY_X       62      /* son ozel tusun adinin yazildigi sutun */
#define KBD_KEY_W       16

#define CLOCK_PERIOD_MS 100
#define SPIN_PERIOD_MS  50
#define LED_SPIN_TICKS  10      /* mavi LED: 10 x 50 ms = 0,5 sn */
#define ECHO_POLL_MS    100

OS_STACK_DEFINE(clock_stack, TASK_STACK);
OS_STACK_DEFINE(kbd_stack,   TASK_STACK);
OS_STACK_DEFINE(echo_stack,  TASK_STACK);
OS_STACK_DEFINE(spin_stack,  TASK_STACK);
OS_STACK_DEFINE(ktest_stack, TASK_STACK);

/* ST-LINK ile okunur: yazi gorevinin aldigi karakter sayisi ve son 8 karakter */
volatile uint32_t echo_count;
volatile uint8_t  echo_last[8];

static uint32_t spi_checks;     /* saat gorevinin yaptigi STATUS yoklamasi */
static uint32_t spi_bad;        /* 0x54 gelmeyen yoklama */

/* p'ye s'yi yazar, width karaktere boslukla tamamlar; yeni konumu dondurur. */
static char *put_field(char *p, const char *s, uint32_t width)
{
    uint32_t n = 0;

    while (s[n] != '\0' && n < width) {
        *p++ = s[n++];
    }
    while (n < width) {
        *p++ = ' ';
        n++;
    }
    return p;
}

static const char *state_name(uint8_t state)
{
    switch (state) {
    case TASK_READY:    return "hazir";
    case TASK_SLEEPING: return "uyuyor";
    case TASK_BLOCKED:  return "bekliyor";
    case TASK_FAULT:    return "TASTI";
    default:            return "?";
    }
}

/* Gorev tablosunu cizer (ileride "ps" komutunun yapacagi is). */
static void draw_task_table(void)
{
    char line[TABLE_WIDTH + 1];
    char num[12];

    for (uint32_t i = 0; i < OS_MAX_TASKS; i++) {
        char    *p = line;
        uint8_t  state = k_tasks[i].state;

        if (state == TASK_FREE) {
            p = put_field(p, "", TABLE_WIDTH);
        } else {
            fmt_u32_pad(i, num, 2, ' ');
            p = put_field(p, num, 4);
            p = put_field(p, k_tasks[i].name, 11);
            p = put_field(p, state_name(state), 10);
            fmt_u32_pad(k_tasks[i].prio, num, 1, ' ');
            p = put_field(p, num, 5);
            fmt_u32_pad(os_task_stack_used(i), num, 4, ' ');
            p = put_field(p, num, 4);
            p = put_field(p, " /", 3);
            fmt_u32_pad(k_tasks[i].stack_size, num, 4, ' ');
            p = put_field(p, num, 5);
        }
        *p = '\0';
        gpu_puts(2, (uint8_t)(ROW_TABLE + i),
                 state == TASK_FAULT ? ATTR_BAD : ATTR_NORMAL, line);
    }
}

static void clock_task(void *arg)
{
    char     text[12];
    char     num[12];
    uint32_t last_sec = 0xFFFFFFFFu;

    (void)arg;
    for (;;) {
        uint32_t sec = os_uptime_ms() / 1000u;

        if (sec != last_sec) {
            last_sec = sec;

            /* ss:dd:ss */
            fmt_u32_pad((sec / 3600u) % 100u, &text[0], 2, '0');
            text[2] = ':';
            fmt_u32_pad((sec / 60u) % 60u, &text[3], 2, '0');
            text[5] = ':';
            fmt_u32_pad(sec % 60u, &text[6], 2, '0');
            gpu_puts(2, ROW_TITLE, ATTR_TITLE, text);

            fmt_u32_pad(busy_count[0], num, 10, ' ');
            gpu_puts(COL_VALUE_X, ROW_BUSY, ATTR_VALUE, num);
            fmt_u32_pad(busy_count[1], num, 10, ' ');
            gpu_puts(COL_VALUE_X, ROW_BUSY + 1, ATTR_VALUE, num);

            /* SPI denetimi: FPGA hala dogru cevap veriyor mu */
            spi_checks++;
            if (gpu_status() != GPU_STATUS_IDLE) {
                spi_bad++;
            }
            fmt_u32_pad(spi_checks, num, 6, ' ');
            gpu_puts(COL_VALUE_X, ROW_SPI, ATTR_VALUE, num);
            fmt_u32_pad(spi_bad + gpu_error_count, num, 4, ' ');
            gpu_puts(COL_VALUE_X + 16, ROW_SPI,
                     (spi_bad + gpu_error_count) == 0 ? ATTR_VALUE : ATTR_BAD, num);

            if (k_stack_fault != 0) {
                gpu_puts(2, ROW_FAULT, ATTR_BAD, "YIGIN TASMASI! gorev no:");
                (void)fmt_u32(k_stack_fault - 1, num);
                gpu_puts(27, ROW_FAULT, ATTR_BAD, num);
            }

            draw_task_table();
        }
        os_sleep(CLOCK_PERIOD_MS);
    }
}

/* Dort cubuk; n. cubuk (50 ms << n)'de bir adim atar. */
static void spin_task(void *arg)
{
    static const char frames[4] = { '|', '/', '-', '\\' };
    uint32_t tick = 0;

    (void)arg;
    for (;;) {
        for (uint32_t n = 0; n < SPIN_COUNT; n++) {
            if ((tick & ((1u << n) - 1u)) == 0u) {
                gpu_putc_at(COL_VALUE_X, (uint8_t)(ROW_SPIN + n),
                            (uint8_t)frames[(tick >> n) & 3u], ATTR_SPIN);
            }
        }
        if (tick % LED_SPIN_TICKS == 0u) {
            led_toggle(LED_BLUE);
        }
        tick++;
        os_sleep(SPIN_PERIOD_MS);
    }
}

/* ---- klavye demosu ---- */

static const char *special_key_name(uint8_t c)
{
    switch (c) {
    case KEY_UP:     return "YUKARI OK";
    case KEY_DOWN:   return "ASAGI OK";
    case KEY_LEFT:   return "SOL OK";
    case KEY_RIGHT:  return "SAG OK";
    case KEY_HOME:   return "HOME";
    case KEY_END:    return "END";
    case KEY_DELETE: return "DELETE";
    case KEY_PGUP:   return "PAGE UP";
    case KEY_PGDN:   return "PAGE DOWN";
    case KEY_ESC:    return "ESC";
    case KEY_TAB:    return "TAB";
    default:         return "?";
    }
}

/* Son KBD_RAW_LOG ham scancode'u eskiden yeniye yazar ("1C F0 1C ..."). */
static void draw_raw_codes(uint32_t count)
{
    static const char digits[] = "0123456789ABCDEF";
    char line[KBD_RAW_LOG * 3 + 1];

    for (uint32_t i = 0; i < KBD_RAW_LOG; i++) {
        char *p = &line[i * 3];

        if (count + i < KBD_RAW_LOG) {
            p[0] = '-';                 /* henuz bu kadar kod gelmedi */
            p[1] = '-';
        } else {
            uint8_t code = kbd_raw_log[(count + i) & (KBD_RAW_LOG - 1)];

            p[0] = digits[code >> 4];
            p[1] = digits[code & 0x0Fu];
        }
        p[2] = ' ';
    }
    line[KBD_RAW_LOG * 3] = '\0';
    gpu_puts(KBD_RAW_X, ROW_KBD, ATTR_VALUE, line);
}

static void show_key_name(const char *name)
{
    char field[KBD_KEY_W + 1];

    *put_field(field, name, KBD_KEY_W) = '\0';
    gpu_puts(KBD_KEY_X, ROW_KBD, ATTR_SPIN, field);
}

/* Klavyeden gelen karakterleri yazi alanina basar (ileride tty'nin isi). */
static void echo_task(void *arg)
{
    uint32_t cx = 0;
    uint32_t cy = 0;
    uint32_t seen = 0xFFFFFFFFu;
    char     name[8];

    (void)arg;
    for (;;) {
        int c = kbd_getc(ECHO_POLL_MS);

        if (kbd_raw_count != seen) {
            seen = kbd_raw_count;
            draw_raw_codes(seen);
        }
        if (c < 0) {
            continue;
        }
        echo_last[echo_count & 7u] = (uint8_t)c;
        echo_count++;

        if (c >= 0x20 && c <= 0x7E) {
            gpu_putc_at((uint8_t)(TYPE_X + cx), (uint8_t)(ROW_TYPE + cy), (uint8_t)c, ATTR_NORMAL);
            cx++;
        } else if (c == KEY_ENTER) {
            cx = TYPE_W;                /* asagidaki satir sonu kurali isletir */
        } else if (c == KEY_BACKSPACE) {
            if (cx > 0) {
                cx--;
            } else if (cy > 0) {
                cy--;
                cx = TYPE_W - 1;
            }
            gpu_putc_at((uint8_t)(TYPE_X + cx), (uint8_t)(ROW_TYPE + cy), ' ', ATTR_NORMAL);
        } else if (c < 0x20 && c != KEY_ESC && c != KEY_TAB) {
            name[0] = 'C'; name[1] = 't'; name[2] = 'r'; name[3] = 'l'; name[4] = '+';
            name[5] = (char)('A' + c - 1);
            name[6] = '\0';
            show_key_name(name);
        } else {
            show_key_name(special_key_name((uint8_t)c));
        }

        if (cx >= TYPE_W) {             /* satir sonu: alt satira; alan dolduysa temizle */
            cx = 0;
            cy++;
            if (cy >= TYPE_H) {
                cy = 0;
                (void)gpu_fill_rect(TYPE_X, ROW_TYPE, TYPE_W, TYPE_H, ' ', ATTR_NORMAL);
            }
        }
        gpu_cursor((uint8_t)(TYPE_X + cx), (uint8_t)(ROW_TYPE + cy), GPU_CURSOR_BLINK);
    }
}

static void draw_static_screen(void)
{
    (void)gpu_clear(ATTR_NORMAL);
    (void)gpu_fill_rect(0, ROW_TITLE, GPU_COLS, 1, ' ', ATTR_TITLE);
    gpu_puts(2, ROW_TITLE, ATTR_TITLE, "--:--:--");
    gpu_puts(14, ROW_TITLE, ATTR_TITLE, "TermOS - Asama 6: klavye (PS/2 ya da PC: termkey.py)");

    gpu_puts(2, ROW_HEAD, ATTR_LABEL, "Ayni anda calisan gorevler:");
    gpu_puts(44, ROW_HEAD, ATTR_LABEL, "ktest (cekirdek oz-testi):");

    gpu_puts(2, ROW_SPIN,     ATTR_NORMAL, "Cubuk 1 ( 50 ms) :");
    gpu_puts(2, ROW_SPIN + 1, ATTR_NORMAL, "Cubuk 2 (100 ms) :");
    gpu_puts(2, ROW_SPIN + 2, ATTR_NORMAL, "Cubuk 3 (200 ms) :");
    gpu_puts(2, ROW_SPIN + 3, ATTR_NORMAL, "Cubuk 4 (400 ms) :");

    gpu_puts(2, ROW_BUSY,     ATTR_NORMAL, "Mesgul gorev A   :");
    gpu_puts(2, ROW_BUSY + 1, ATTR_NORMAL, "Mesgul gorev B   :");
    gpu_puts(2, ROW_SPI,      ATTR_NORMAL, "SPI yoklama      :");
    gpu_puts(COL_VALUE_X + 8, ROW_SPI, ATTR_NORMAL, "hata:");

    gpu_puts(2, ROW_TABLE_HEAD, ATTR_LABEL, "No  Ad         Durum     Onc  Yigin (bayt)");

    gpu_puts(2, ROW_KBD, ATTR_LABEL, "Klavye | son scancode:");
    gpu_puts(KBD_KEY_X - 10, ROW_KBD, ATTR_LABEL, "ozel tus:");
    gpu_cursor(TYPE_X, ROW_TYPE, GPU_CURSOR_BLINK);
}

int main(void)
{
    uint32_t core_hz;

    core_hz = clock_init();
    led_init();
    if (core_hz != CORE_HZ_FULL) {
        led_on(LED_ORANGE);
    }

    os_init(core_hz);           /* gpu_* fonksiyonlari mutex kullandigi icin once cekirdek */
    gpu_init(core_hz == CORE_HZ_FULL ? SPI_BR_DIV8 : SPI_BR_DIV64);
    if (gpu_wait_ready() == 0) {
        led_on(LED_GREEN);
    } else {
        led_on(LED_RED);
    }

    draw_static_screen();
    kbd_init();

    (void)os_task_create(clock_task, 0, OS_PRIO_NORMAL, "saat",  clock_stack, TASK_STACK);
    (void)os_task_create(spin_task,  0, OS_PRIO_NORMAL, "cubuk", spin_stack,  TASK_STACK);
    (void)os_task_create(ktest_task, 0, OS_PRIO_NORMAL, "ktest", ktest_stack, TASK_STACK);
    (void)os_task_create(kbd_task,   0, OS_PRIO_HIGH,   "klavye", kbd_stack,  TASK_STACK);
    (void)os_task_create(echo_task,  0, OS_PRIO_NORMAL, "yazi",  echo_stack,  TASK_STACK);

    os_start();
}
