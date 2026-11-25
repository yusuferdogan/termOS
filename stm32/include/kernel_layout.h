/*
 * kernel_layout.h — C ve assembly arasinda PAYLASILAN sabitler
 *
 * Hem .c hem .S dosyalari include eder; bu yuzden burada yalnizca #define
 * bulunur (C bildirimi yok). Bir sabit iki tarafta da kullaniliyorsa tek
 * tanimi buradadir.
 *
 * Asama 4: LED numaralari, SPI hiz kodlari, GPU komutlari ve renkler.
 * Sonraki asamalarda TCB ofsetleri, syscall numaralari, hata kodlari eklenecek.
 */
#ifndef KERNEL_LAYOUT_H
#define KERNEL_LAYOUT_H

/* ---- Kart ustu LED'ler (GPIOD pin 12 + numara) ---- */
#define LED_GREEN           0       /* PD12 */
#define LED_ORANGE          1       /* PD13 */
#define LED_RED             2       /* PD14 */
#define LED_BLUE            3       /* PD15 */
#define LED_FIRST_PIN       12

/* ---- SPI2 hiz kodu: SCK = APB1 (42 MHz) / 2^(kod + 1) ---- */
#define SPI_BR_DIV8         2       /* 5,25 MHz (FPGA siniri ~6 MHz) */
#define SPI_BR_DIV64        5       /* 656 kHz (ilk test) */

/* ---- GPU pinleri (GPIOB) ---- */
#define GPU_PIN_KEY_IRQ     11      /* giris  <- FPGA PIN_53 */
#define GPU_PIN_NSS         12      /* cikis  -> FPGA PIN_43 */
#define GPU_PIN_SCK         13      /* SPI2   -> FPGA PIN_50 */
#define GPU_PIN_MISO        14      /* SPI2   <- FPGA PIN_51 */
#define GPU_PIN_MOSI        15      /* SPI2   -> FPGA PIN_46 */
#define GPU_SPI_AF          5       /* PB13/14/15 icin SPI2 = AF5 */

/* ---- GPU komutlari (CLAUDE.md bolum 3) ---- */
#define GPU_OP_NOP          0x00
#define GPU_OP_PUTC_AT      0x01
#define GPU_OP_WRITE        0x02
#define GPU_OP_CLEAR        0x03
#define GPU_OP_SCROLL       0x04
#define GPU_OP_CURSOR       0x05
#define GPU_OP_FILL_RECT    0x06
#define GPU_OP_STATUS       0x07

#define GPU_STATUS_IDLE     0x54    /* bosta: mesgul biti 0 + kimlik 0x54 */
#define GPU_STATUS_BUSY     0x80    /* bit 7: doldurma suruyor */
#define GPU_STATUS_ID_MASK  0x7F
#define GPU_READY_TRIES     1000    /* gpu_wait_ready en fazla bu kadar sorar */

#define GPU_COLS            80
#define GPU_ROWS            30

#define GPU_CURSOR_HIDDEN   0
#define GPU_CURSOR_STEADY   1
#define GPU_CURSOR_BLINK    2

/* ---- Renkler: attr = (arka plan << 4) | yazi; bit 2 = R, bit 1 = G, bit 0 = B ---- */
#define COL_BLACK           0
#define COL_BLUE            1
#define COL_GREEN           2
#define COL_CYAN            3
#define COL_RED             4
#define COL_MAGENTA         5
#define COL_YELLOW          6
#define COL_WHITE           7
#define GPU_ATTR(fg, bg)    (((bg) << 4) | (fg))

/* ---- gpio_config() ayar sozcugu ---- */
#define GPIO_CFG_MODE_IN    0x000   /* bit [1:0] mod */
#define GPIO_CFG_MODE_OUT   0x001
#define GPIO_CFG_MODE_AF    0x002
#define GPIO_CFG_OPENDRAIN  0x004   /* bit [2]   cikis tipi */
#define GPIO_CFG_SPEED_LOW  0x000   /* bit [4:3] hiz */
#define GPIO_CFG_SPEED_MED  0x008
#define GPIO_CFG_SPEED_HIGH 0x010
#define GPIO_CFG_PULLUP     0x020   /* bit [6:5] cekme direnci */
#define GPIO_CFG_PULLDOWN   0x040
#define GPIO_CFG_AF(n)      ((n) << 7)  /* bit [10:7] alternatif fonksiyon */

#endif /* KERNEL_LAYOUT_H */
