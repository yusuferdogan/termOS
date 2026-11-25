/*
 * main.c — Asama 5 demosu: cekirdek uzerinde ayni anda calisan gorevler
 *
 * main yalnizca donanimi ve cekirdegi kurar, sabit ekrani cizer, gorevleri
 * olusturur ve os_start ile islemciyi zamanlayiciya birakir (geri donmez).
 *
 * Gorevler:
 *   saat     sol ustte calisma suresi; saniyede bir gorev tablosu, mesgul
 *            sayaclari ve SPI denetimi
 *   led      mavi LED'i 0,5 sn'de bir degistirir
 *   cubuk    dort satirda farkli hizlarda donen cubuk
 *   ktest    cekirdek oz-testi; bitince hic uyumayan iki "mesgul" gorev birakir
 *
 * LED'ler:  mavi yanip sonuyor = led gorevi calisiyor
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

#define CLOCK_PERIOD_MS 100
#define LED_PERIOD_MS   500
#define SPIN_PERIOD_MS  50

OS_STACK_DEFINE(clock_stack, TASK_STACK);
OS_STACK_DEFINE(led_stack,   TASK_STACK);
OS_STACK_DEFINE(spin_stack,  TASK_STACK);
OS_STACK_DEFINE(ktest_stack, TASK_STACK);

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

static void led_task(void *arg)
{
    (void)arg;
    for (;;) {
        led_toggle(LED_BLUE);
        os_sleep(LED_PERIOD_MS);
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
        tick++;
        os_sleep(SPIN_PERIOD_MS);
    }
}

static void draw_static_screen(void)
{
    (void)gpu_clear(ATTR_NORMAL);
    gpu_cursor(0, 0, GPU_CURSOR_HIDDEN);
    (void)gpu_fill_rect(0, ROW_TITLE, GPU_COLS, 1, ' ', ATTR_TITLE);
    gpu_puts(2, ROW_TITLE, ATTR_TITLE, "--:--:--");
    gpu_puts(14, ROW_TITLE, ATTR_TITLE, "TermOS - Asama 5: cekirdek (gorevler, uyku, kilitler)");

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

    (void)os_task_create(clock_task, 0, OS_PRIO_NORMAL, "saat",  clock_stack, TASK_STACK);
    (void)os_task_create(led_task,   0, OS_PRIO_NORMAL, "led",   led_stack,   TASK_STACK);
    (void)os_task_create(spin_task,  0, OS_PRIO_NORMAL, "cubuk", spin_stack,  TASK_STACK);
    (void)os_task_create(ktest_task, 0, OS_PRIO_NORMAL, "ktest", ktest_stack, TASK_STACK);

    os_start();
}
