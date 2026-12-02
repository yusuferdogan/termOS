/*
 * drivers.h — assembly ile yazilmis fonksiyonlarin C prototipleri (Asama 4)
 *
 * Buradaki her fonksiyon src/kernel/ ya da src/drivers/ altindaki bir .S
 * dosyasindadir ve AAPCS cagri kuralina uyar.
 */
#ifndef DRIVERS_H
#define DRIVERS_H

#include <stddef.h>
#include <stdint.h>
#include "kernel_layout.h"

/* ---- kernel/clock.S ---- */
/* HSE + PLL ile 168 MHz'e gecer. Donus: cekirdek saati (Hz). HSE ya da PLL
 * baslamazsa HSI'da kalir ve 16000000 dondurur. */
uint32_t clock_init(void);

/* ---- drivers/gpio.S ---- */
/* cfg: GPIO_CFG_* sabitlerinin VEYA'si. Kesmeye karsi guvenli DEGIL. */
void gpio_config(uint32_t port_base, uint32_t pin, uint32_t cfg);

/* ---- drivers/led.S ---- */
void led_init(void);
void led_on(uint32_t led);              /* LED_GREEN / ORANGE / RED / BLUE */
void led_off(uint32_t led);
void led_toggle(uint32_t led);

/* ---- drivers/flash.S ---- yalnizca dosya sistemi sektorlerine (10, 11) dokunur */
extern volatile uint32_t flash_last_sr;
void     flash_init(void);              /* cevrim sayacini acar */
uint32_t cyc_read(void);                /* islemci cevrim sayaci */
int      flash_erase_sector(uint32_t sector);   /* 0 / -1; ~1-2 s, sistem durur */
int      flash_write(uint32_t addr, const void *src, uint32_t words);   /* 0 / -1 */

uint32_t led_get(uint32_t led);         /* 1 = yaniyor, 0 = sonuk */

/* ---- drivers/spi2.S ---- */
void    spi2_init(uint32_t br);         /* br: SPI_BR_DIV* */
void    spi2_set_speed(uint32_t br);
uint8_t spi2_xfer(uint8_t out);         /* bir bayt gonder, ayni anda geleni dondur */
void    spi2_select(void);              /* NSS dusuk */
void    spi2_deselect(void);            /* aktarim bitince NSS yuksek */

/* ---- drivers/gpu.S ----
 * Hepsi gpu_mutex ile korunur; os_init'ten sonra, gorevden ya da acilistan cagrilir. */
extern volatile uint32_t gpu_error_count;   /* cevapsiz kalan gpu_wait_ready sayisi */
void    gpu_init(uint32_t br);
uint8_t gpu_status(void);               /* 0x54 bosta, 0xD4 mesgul */
int     gpu_wait_ready(void);           /* 0 = hazir, -1 = zaman asimi / cevap yok */
int     gpu_clear(uint8_t attr);                                /* bitene kadar bekler */
int     gpu_scroll(uint8_t n);                                  /* bitene kadar bekler */
int     gpu_fill_rect(uint8_t x, uint8_t y, uint8_t w, uint8_t h,
                      uint8_t ch, uint8_t attr);                /* bitene kadar bekler */
void    gpu_putc_at(uint8_t x, uint8_t y, uint8_t ch, uint8_t attr);
void    gpu_write(uint8_t x, uint8_t y, uint8_t attr, const char *buf, uint32_t len);
void    gpu_puts(uint8_t x, uint8_t y, uint8_t attr, const char *str);
void    gpu_cursor(uint8_t x, uint8_t y, uint8_t mode);
uint8_t gpu_read_key(void);             /* FPGA tus FIFO'sundan bir scancode; bossa 0 */

/* ---- drivers/gfx.S ----
 * Grafik komutlari; gpu.S ile ayni kilidi (gpu_mutex) kullanir. */
uint8_t gfx_status(void);                               /* GFX_ST_* bitleri */
void    gfx_send(const uint8_t *buf, uint32_t len);     /* TAM komutlar, tek SPI cercevesi */

/* ---- drivers/kbd.S ---- */
extern volatile uint8_t  kbd_raw_log[KBD_RAW_LOG];  /* son ham scancode'lar (dairesel) */
extern volatile uint32_t kbd_raw_count;             /* simdiye kadar okunan scancode sayisi */
void    kbd_init(void);                 /* os_init'ten sonra, os_start'tan once */
void    kbd_task(void *arg);            /* yuksek oncelikli gorev olarak calistirilir */
int     kbd_getc(uint32_t timeout_ms);  /* karakter (0..255) ya da -1 (zaman asimi) */
uint8_t kbd_translate(uint8_t scancode);/* scancode -> karakter; karakter uretmiyorsa 0 */
void    kbd_reset_state(void);          /* Shift/Ctrl/Caps durumunu sifirlar (ktest icin) */

/* Hata ayiklama girisi (klavye yokken): PC, ST-LINK ile buf'a karakter koyup wr'yi
 * artirir; klavye gorevi KBD_POLL_MS'de bir bakar ve karakterleri klavyeden gelmis
 * gibi kuyruga koyar. Karakterler CEVRILMIS koddur (ASCII, KEY_*), scancode degil. */
typedef struct {
    volatile uint32_t wr;
    volatile uint32_t rd;
    volatile uint8_t  buf[KBD_INJ_LEN];
} kbd_inject_t;
_Static_assert(offsetof(kbd_inject_t, wr)  == KBD_INJ_WR,   "KBD_INJ_WR");
_Static_assert(offsetof(kbd_inject_t, rd)  == KBD_INJ_RD,   "KBD_INJ_RD");
_Static_assert(offsetof(kbd_inject_t, buf) == KBD_INJ_BUF,  "KBD_INJ_BUF");
_Static_assert(sizeof(kbd_inject_t)        == KBD_INJ_SIZE, "KBD_INJ_SIZE");
extern kbd_inject_t kbd_inject;
void    kbd_inject_poll(void);          /* kutuyu bosaltir; kbd_task cagirir */

#endif /* DRIVERS_H */
