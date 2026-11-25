/*
 * main.c — Asama 4 deneme programi: STM32 -> SPI -> FPGA -> monitor
 *
 * Ne yapar:
 *   1. Saati 168 MHz'e cikarir, LED'leri ve SPI2'yi kurar (656 kHz).
 *   2. FPGA'ya STATUS sorar: 0x54 gelirse YESIL, gelmezse KIRMIZI LED yanar.
 *   3. Ekrani temizleyip karsilama ekranini cizer (butun metin komutlarini
 *      en az bir kez kullanir).
 *   4. SPI'yi 5,25 MHz'e cikarip 1000 STATUS sorgusuyla dener; hata yoksa
 *      o hizda kalir, varsa 656 kHz'e doner.
 *   5. Saniyede bir sayaci artirir ve MAVI LED'i degistirir.
 *
 * LED'ler:  mavi yanip sonuyor = program calisiyor
 *           yesil = FPGA cevap verdi, kirmizi = cevap yok / yanlis
 *           turuncu = 8 MHz kristal (HSE) baslamadi, 16 MHz ic saatle calisiyor
 *           dordu birden sabit = beklenmeyen istisna (startup.S Default_Handler)
 *
 * Bu dosya gecicidir; Asama 5'te yerini cekirdek gorevleri alacak.
 */
#include <stdint.h>
#include "drivers.h"

#define ATTR_NORMAL  GPU_ATTR(COL_WHITE,  COL_BLACK)
#define ATTR_TITLE   GPU_ATTR(COL_WHITE,  COL_BLUE)
#define ATTR_OK      GPU_ATTR(COL_GREEN,  COL_BLACK)
#define ATTR_BAD     GPU_ATTR(COL_RED,    COL_BLACK)
#define ATTR_LABEL   GPU_ATTR(COL_CYAN,   COL_BLACK)
#define ATTR_VALUE   GPU_ATTR(COL_YELLOW, COL_BLACK)

#define CORE_HZ_FULL        168000000u
#define FAST_TEST_COUNT     1000u

#define ROW_TITLE           0
#define ROW_HELLO           2
#define ROW_STATUS          4
#define ROW_CLOCK           5
#define ROW_SPEED           6
#define ROW_COUNTER         8
#define ROW_COLORS          10
#define ROW_BOX             12
#define ROW_SCROLL_NOTE     28
#define COL_VALUE_X         16

/* Sayiyi onluk yaziya cevirir; buf en az 11 bayt olmali. */
static void u32_to_dec(uint32_t value, char *buf)
{
    char tmp[10];
    int  n = 0;

    do {
        tmp[n++] = (char)('0' + (value % 10u));
        value /= 10u;
    } while (value != 0u);
    while (n > 0) {
        *buf++ = tmp[--n];
    }
    *buf = '\0';
}

/* Bir bayti "0xNN" olarak yazar; buf en az 5 bayt olmali. */
static void u8_to_hex(uint8_t value, char *buf)
{
    static const char digits[] = "0123456789ABCDEF";

    buf[0] = '0';
    buf[1] = 'x';
    buf[2] = digits[value >> 4];
    buf[3] = digits[value & 0x0Fu];
    buf[4] = '\0';
}

/* 5,25 MHz'de art arda STATUS sorar; dogru cevap sayisini dondurur. */
static uint32_t fast_spi_test(void)
{
    uint32_t good = 0;

    spi2_set_speed(SPI_BR_DIV8);
    for (uint32_t i = 0; i < FAST_TEST_COUNT; i++) {
        if (gpu_status() == GPU_STATUS_IDLE) {
            good++;
        }
    }
    return good;
}

int main(void)
{
    char     num[12];
    uint32_t core_hz;
    uint8_t  status;
    uint32_t good;
    uint32_t counter = 0;

    core_hz = clock_init();
    delay_init(core_hz);
    led_init();
    if (core_hz != CORE_HZ_FULL) {
        led_on(LED_ORANGE);
    }

    gpu_init(SPI_BR_DIV64);
    delay_ms(10);

    status = gpu_status();
    if (status == GPU_STATUS_IDLE) {
        led_on(LED_GREEN);
    } else {
        led_on(LED_RED);
    }

    /* Cevap gelmese de cizmeyi dene: yalnizca MISO hatti kopuksa yazi yine gorunur. */
    (void)gpu_clear(ATTR_NORMAL);
    gpu_cursor(0, 0, GPU_CURSOR_HIDDEN);

    /* SCROLL denemesi: en alt satira yaz, 1 satir kaydir -> yazi 28. satira cikmali */
    gpu_puts(2, GPU_ROWS - 1, ATTR_LABEL,
             "SCROLL testi: bu satir alttan ikinci satirda (28) gorunmeli");
    (void)gpu_scroll(1);

    (void)gpu_fill_rect(0, ROW_TITLE, GPU_COLS, 1, ' ', ATTR_TITLE);
    gpu_puts(2, ROW_TITLE, ATTR_TITLE, "TermOS - Asama 4: STM32F407 -> SPI -> FPGA GPU");

    gpu_puts(2, ROW_HELLO, ATTR_NORMAL,
             "Merhaba! Bu ekrani STM32, SPI komutlariyla cizdi.");

    gpu_puts(2, ROW_STATUS, ATTR_LABEL, "GPU STATUS  :");
    u8_to_hex(status, num);
    gpu_puts(COL_VALUE_X, ROW_STATUS, ATTR_VALUE, num);
    if (status == GPU_STATUS_IDLE) {
        gpu_puts(COL_VALUE_X + 5, ROW_STATUS, ATTR_OK, "tamam (beklenen 0x54)");
    } else {
        gpu_puts(COL_VALUE_X + 5, ROW_STATUS, ATTR_BAD, "HATA (beklenen 0x54)");
    }

    gpu_puts(2, ROW_CLOCK, ATTR_LABEL, "Sistem saati:");
    if (core_hz == CORE_HZ_FULL) {
        gpu_puts(COL_VALUE_X, ROW_CLOCK, ATTR_OK, "168 MHz (HSE + PLL)");
    } else {
        gpu_puts(COL_VALUE_X, ROW_CLOCK, ATTR_BAD, "16 MHz (HSE baslamadi, HSI)");
    }

    /* Hizli SPI denemesi (yalnizca tam saatte; HSI'da SCK zaten cok dusuk) */
    gpu_puts(2, ROW_SPEED, ATTR_LABEL, "SPI hizi    :");
    if (core_hz == CORE_HZ_FULL && status == GPU_STATUS_IDLE) {
        good = fast_spi_test();
        if (good == FAST_TEST_COUNT) {
            gpu_puts(COL_VALUE_X, ROW_SPEED, ATTR_OK,
                     "5,25 MHz (1000 / 1000 STATUS dogru)");
        } else {
            spi2_set_speed(SPI_BR_DIV64);
            gpu_puts(COL_VALUE_X, ROW_SPEED, ATTR_BAD,
                     "656 kHz (5,25 MHz'de dogru cevap:      / 1000)");
            u32_to_dec(good, num);
            gpu_puts(COL_VALUE_X + 34, ROW_SPEED, ATTR_VALUE, num);
        }
    } else {
        gpu_puts(COL_VALUE_X, ROW_SPEED, ATTR_VALUE, "dusuk hiz (hizli deneme yapilmadi)");
    }

    gpu_puts(2, ROW_COUNTER, ATTR_LABEL, "Sayac       :");
    gpu_puts(COL_VALUE_X + 12, ROW_COUNTER, ATTR_NORMAL, "(saniyede bir artar)");

    /* PUTC_AT ile sekiz renk */
    gpu_puts(2, ROW_COLORS, ATTR_LABEL, "Renkler     :");
    for (uint8_t c = 0; c < 8; c++) {
        gpu_putc_at((uint8_t)(COL_VALUE_X + 3 * c), ROW_COLORS, 0xDB, GPU_ATTR(c, COL_BLUE));
        gpu_putc_at((uint8_t)(COL_VALUE_X + 3 * c + 1), ROW_COLORS, 0xDB, GPU_ATTR(c, COL_BLUE));
    }

    /* FILL_RECT ile ic ice iki kutu */
    (void)gpu_fill_rect(2, ROW_BOX, 30, 5, ' ', GPU_ATTR(COL_BLACK, COL_GREEN));
    (void)gpu_fill_rect(4, ROW_BOX + 1, 26, 3, ' ', GPU_ATTR(COL_YELLOW, COL_RED));
    gpu_puts(6, ROW_BOX + 2, GPU_ATTR(COL_YELLOW, COL_RED), "FILL_RECT ile cizildi");

    for (;;) {
        u32_to_dec(counter, num);
        gpu_puts(COL_VALUE_X, ROW_COUNTER, ATTR_VALUE, num);
        /* yanip sonen imlec sayinin hemen arkasinda */
        uint8_t len = 0;
        while (num[len] != '\0') {
            len++;
        }
        gpu_cursor((uint8_t)(COL_VALUE_X + len), ROW_COUNTER, GPU_CURSOR_BLINK);
        led_toggle(LED_BLUE);
        delay_ms(1000);
        counter++;
    }
}
