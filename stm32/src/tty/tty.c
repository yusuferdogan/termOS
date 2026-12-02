/*
 * tty.c — konsol aygiti: console.c + ldisc.c'yi donanima baglar
 *
 *   yazma:  tty_write -> console (ANSI, imlec, kaydirma) -> gpu surucusu -> FPGA
 *   okuma:  tty_read  <- ldisc (satir tamponu, yanki) <- kbd_getc <- klavye gorevi
 *
 * Satir disiplini ayri bir gorevde degil, OKUYAN gorevin icinde calisir:
 * tty_read, veri hazir olana kadar klavye kuyrugundan tus alip ldisc'e verir.
 * Kimse okumuyorken basilan tuslar klavye kuyrugunda (32 tus) bekler ve
 * yankilari ancak biri okumaya baslayinca gorunur.
 *
 * Kilitler: out_lock konsolun durumunu korur (iki gorevin yazisi bir ANSI
 * dizisinin ortasinda karismaz); in_lock ayni anda tek okuyucuya izin verir.
 * Yanki, okuyan gorev in_lock'u tutarken out_lock'u alir; ters sira hic
 * kullanilmadigi icin kilitlenme olmaz.
 *
 * Uygulamalar buraya VFS uzerinden ulasir: fd 0, 1, 2 /dev/tty'ye aciktir (vfs/devfs.c).
 */
#include "tty.h"
#include "console.h"
#include "drivers.h"
#include "gfxdev.h"
#include "kernel.h"
#include "ldisc.h"

volatile uint32_t tty_stat_keys;
volatile uint32_t tty_stat_out;

static console_t  con;
static ldisc_t    ld;
static os_mutex_t out_lock;
static os_mutex_t in_lock;

/* ---- console islemleri -> GPU surucusu ---- */
static void op_write(uint8_t x, uint8_t y, uint8_t attr, const char *buf, uint32_t len)
{
    gpu_write(x, y, attr, buf, len);
}

static void op_clear(uint8_t attr)
{
    (void)gpu_clear(attr);
}

static void op_scroll(uint8_t n)
{
    (void)gpu_scroll(n);
}

static void op_fill(uint8_t x, uint8_t y, uint8_t w, uint8_t h, uint8_t ch, uint8_t attr)
{
    (void)gpu_fill_rect(x, y, w, h, ch, attr);
}

static void op_cursor(uint8_t x, uint8_t y, uint8_t mode)
{
    gpu_cursor(x, y, mode);
}

static const con_ops_t gpu_ops = { op_write, op_clear, op_scroll, op_fill, op_cursor };

static void echo_cb(void *ctx, const char *buf, uint32_t len)
{
    (void)ctx;
    (void)tty_write(buf, len);
}

void tty_init(void)
{
    console_init(&con, &gpu_ops);
    ldisc_init(&ld, echo_cb, 0);
}

/* /dev/gfx acikken ekran onu acan gorevindir: baska gorevlerin yazdiklari
 * cizilmez (atilir). Sahibi yazabilir; grafik + metin modundaki baslik satiri
 * boyle yazilir. */
int tty_write(const char *buf, uint32_t n)
{
    int owner = gfxdev_owner();

    if (owner >= 0 && (uint32_t)owner != os_current_id()) {
        return (int)n;
    }
    (void)os_mutex_lock(&out_lock);
    console_write(&con, buf, n);
    tty_stat_out += n;
    (void)os_mutex_unlock(&out_lock);
    return (int)n;
}

void tty_puts(const char *str)
{
    uint32_t n = 0;

    while (str[n] != '\0') {
        n++;
    }
    (void)tty_write(str, n);
}

int tty_read(char *buf, uint32_t n)
{
    uint32_t got;

    if (n == 0) {
        return 0;
    }
    (void)os_mutex_lock(&in_lock);
    while (!ldisc_ready(&ld)) {
        int c = kbd_getc(OS_WAIT_FOREVER);

        if (c > 0) {
            tty_stat_keys++;
            ldisc_input(&ld, (uint8_t)c);
        }
    }
    got = ldisc_read(&ld, buf, n);
    (void)os_mutex_unlock(&in_lock);
    return (int)got;
}

int tty_poll(uint32_t timeout_ms)
{
    uint32_t start = os_uptime_ms();
    int ready;

    (void)os_mutex_lock(&in_lock);
    for (;;) {
        uint32_t passed;
        int c;

        if (ldisc_ready(&ld)) {
            ready = 1;
            break;
        }
        passed = os_uptime_ms() - start;
        c = kbd_getc(passed < timeout_ms ? timeout_ms - passed : OS_NO_WAIT);
        if (c <= 0) {
            ready = 0;                  /* sure doldu */
            break;
        }
        tty_stat_keys++;
        ldisc_input(&ld, (uint8_t)c);   /* kanonik kipte satir tamamlanana kadar hazir sayilmaz */
    }
    (void)os_mutex_unlock(&in_lock);
    return ready;
}

int tty_set_mode(uint32_t mode)
{
    int r;

    (void)os_mutex_lock(&in_lock);
    r = ldisc_set_mode(&ld, mode);
    (void)os_mutex_unlock(&in_lock);
    return r == 0 ? 0 : -E_INVAL;
}
