/*
 * main.c — acilis: donanimi ve cekirdegi kurar, gorevleri baslatir
 *
 * main, os_start ile islemciyi zamanlayiciya birakir ve geri donmez.
 *
 * Gorevler:
 *   klavye  (drivers/kbd.S, cekirdek gorevi, yuksek oncelik) FPGA'dan ya da
 *           PC'den (tools/termkey.py) gelen tuslari karakter kuyruguna koyar
 *   init    (cekirdek gorevi) ktest'i calistirir, sonra uygulamayi baslatir ve biter
 *   demo    (apps/demo.c, AYRICALIKSIZ) sistem cagrilariyla konsolu kullanir
 *
 * LED'ler:  yesil = FPGA cevap verdi, kirmizi = vermedi
 *           turuncu = 8 MHz kristal baslamadi (16 MHz ic saat)
 *           dordu birden sabit = beklenmeyen istisna
 *
 * Bu dosya gecicidir; shell geldiginde demo'nun yerini /etc/rc ve shell alacak.
 */
#include <stdint.h>
#include "drivers.h"
#include "fmt.h"
#include "fs_dev.h"
#include "kernel.h"
#include "tty.h"

#define CORE_HZ_FULL    168000000u
#define KBD_STACK       1024
#define INIT_STACK      2048
#define DEMO_STACK      2048
#define SYNC_STACK      2048

OS_STACK_DEFINE(kbd_stack,  KBD_STACK);
OS_STACK_DEFINE(init_stack, INIT_STACK);
OS_STACK_DEFINE(demo_stack, DEMO_STACK);
OS_STACK_DEFINE(sync_stack, SYNC_STACK);

void demo_task(void *arg);              /* apps/demo.c */

static void init_task(void *arg)
{
    persist_stats_t ps;
    char num[12];

    (void)arg;
    tty_puts("TermOS aciliyor...\n");
    persist_get(&ps);
    if (ps.loaded) {
        tty_puts("Dosya sistemi flash'tan yuklendi (kayit no ");
        (void)fmt_u32(ps.seq, num);
        tty_puts(num);
        tty_puts(").\n\n");
    } else {
        tty_puts("Flash'ta gecerli kayit yok: dosya sistemi yeni formatlandi.\n\n");
    }
    ktest_task(0);                      /* shell gelene kadar oz-test her acilista calisir */
    (void)os_task_create(sync_task, 0, OS_PRIO_NORMAL, "sync", sync_stack, SYNC_STACK);
    (void)os_task_create(demo_task, 0, OS_PRIO_NORMAL | OS_TASK_USER, "demo",
                         demo_stack, DEMO_STACK);
    /* fonksiyon doner: init gorevi biter */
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

    tty_init();
    fs_init(core_hz);           /* VFS + TermFS (flash'tan) + /dev + /proc; fd 0-2 = /dev/tty */
    kbd_init();

    (void)os_task_create(kbd_task,  0, OS_PRIO_HIGH,   "klavye", kbd_stack,  KBD_STACK);
    (void)os_task_create(init_task, 0, OS_PRIO_NORMAL, "init",   init_stack, INIT_STACK);

    os_start();
}
