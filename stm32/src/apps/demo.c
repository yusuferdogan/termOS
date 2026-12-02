/*
 * demo.c — Asama 7 demosu: AYRICALIKSIZ bir uygulama
 *
 * Bu dosya cekirdegin ya da suruculerin hicbir fonksiyonunu cagirmaz; yalnizca
 * sistem cagrilarini (syscall.h) kullanir. Ekrana yazmak icin sys_write,
 * klavyeden okumak icin sys_read. Renkler ve imlec ANSI dizileriyle.
 *
 * Komutlar: temizle, sure, ham (tek tus kipi; q ile cikilir). Baska ne
 * yazilirsa renkli olarak geri basilir. Shell (Asama 11) gelince kalkacak.
 */
#include <stdint.h>
#include "fmt.h"
#include "syscall.h"

#define LINE_MAX    128
#define ESC         "\x1b"

/* ST-LINK ile okunabilen sayaclar */
volatile uint32_t demo_control;         /* gorevin okudugu CONTROL degeri */
volatile uint32_t demo_lines;           /* okunan satir sayisi */
volatile uint32_t demo_last_len;        /* son satirin boyu ('\n' haric) */
volatile uint8_t  demo_last[16];        /* son satirin basi */

static uint32_t str_len(const char *s)
{
    uint32_t n = 0;

    while (s[n] != '\0') {
        n++;
    }
    return n;
}

static int str_eq(const char *a, const char *b)
{
    while (*a != '\0' && *a == *b) {
        a++;
        b++;
    }
    return *a == *b;
}

static void out(const char *s)
{
    (void)sys_write(1, s, str_len(s));
}

static void out_u32(uint32_t v)
{
    char num[12];

    (void)fmt_u32(v, num);
    out(num);
}

static void banner(void)
{
    uint32_t control;

    __asm__ volatile ("mrs %0, control" : "=r" (control));
    demo_control = control;

    out("\n" ESC "[44;37m TermOS - Asama 7: sistem cagrilari (SVC) ve konsol " ESC "[0m\n\n");
    out("Bu yaziyi ayricaliksiz bir gorev sys_write ile basiyor.\n");
    out("  gorev no (sys_getpid) : ");
    out_u32((uint32_t)sys_getpid());
    out("\n  CONTROL yazmaci       : ");
    out_u32(control);
    out((control & 1u) ? "  " ESC "[32m(bit 0 = 1: ayricaliksiz)" ESC "[0m\n"
                       : "  " ESC "[41;37m(bit 0 = 0: AYRICALIKLI, hata!)" ESC "[0m\n");
    out("  renkler               : "
        ESC "[31mkirmizi " ESC "[32myesil " ESC "[33msari " ESC "[34mmavi "
        ESC "[35mmor " ESC "[36mcamgobegi " ESC "[37mbeyaz" ESC "[0m\n");
    out("  arka planlar          : "
        ESC "[41m    " ESC "[42m    " ESC "[43m    " ESC "[44m    "
        ESC "[45m    " ESC "[46m    " ESC "[47m    " ESC "[0m\n\n");
    out("Bir satir yazip Enter'a bas. Komutlar: " ESC "[33mtemizle  sure  ham" ESC "[0m\n");
}

/* Ham kip: her tus aninda gelir, yanki yok. q ile cikilir. */
static void raw_demo(void)
{
    static const char digits[] = "0123456789ABCDEF";
    char hex[3];
    char key;

    out("Ham kip: basilan her tusun kodu yazilir. Cikis: q\n");
    (void)sys_tty_mode(TTY_MODE_RAW);
    for (;;) {
        if (sys_read(0, &key, 1) != 1) {
            continue;
        }
        if (key == 'q') {
            break;
        }
        hex[0] = digits[((uint8_t)key) >> 4];
        hex[1] = digits[((uint8_t)key) & 0x0Fu];
        hex[2] = '\0';
        out(ESC "[36m0x");
        out(hex);
        out(ESC "[0m ");
    }
    (void)sys_tty_mode(TTY_MODE_CANON);
    out("\nKanonik kipe donuldu.\n");
}

void demo_task(void *arg)
{
    static char line[LINE_MAX];
    int n;

    (void)arg;
    banner();
    for (;;) {
        out(ESC "[32mtermos" ESC "[0m:" ESC "[36m/" ESC "[0m$ ");
        n = sys_read(0, line, sizeof line - 1);
        if (n <= 0) {
            continue;
        }
        if (line[n - 1] == '\n') {
            n--;
        }
        line[n] = '\0';
        demo_last_len = (uint32_t)n;
        for (uint32_t i = 0; i < sizeof demo_last; i++) {
            demo_last[i] = (uint8_t)(i < (uint32_t)n ? line[i] : 0);
        }
        demo_lines++;

        if (n == 0) {
            continue;
        }
        if (str_eq(line, "temizle")) {
            out(ESC "[2J");
        } else if (str_eq(line, "sure")) {
            out("acilistan beri ");
            out_u32(sys_uptime_ms() / 1000u);
            out(" saniye\n");
        } else if (str_eq(line, "ham")) {
            raw_demo();
        } else {
            out("yazdin (");
            out_u32((uint32_t)n);
            out(" karakter): " ESC "[33m");
            out(line);
            out(ESC "[0m\n");
        }
    }
}
