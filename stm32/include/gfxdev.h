/*
 * gfxdev.h — /dev/gfx aygit dosyasinin mantigi (vfs/gfxdev.c)
 *
 * Uygulama grafik komutlarini bu dosyaya PAKET olarak yazar. Paket, SPI
 * protokolundeki baytlarin aynisidir (CLAUDE.md bolum 3):
 *
 *   0x10 GFX_MODE   mode                         (0 metin, 1 grafik, 2 grafik + metin)
 *   0x11 GFX_CLEAR  color
 *   0x12 LINE       x0 y0 x1 y1 color
 *   0x13 TRI        x0 y0 x1 y1 x2 y2 color
 *   0x14 SWAP
 *
 * Bir write() cagrisi bir ya da daha fazla TAM komut tasir.
 *
 *   write : once tamami denetlenir (bilinmeyen opcode, yarim komut, mode > 2:
 *           -E_INVAL, hicbir sey gonderilmez); sonra FPGA'nin komut FIFO'su
 *           tasmayacak sekilde parca parca gonderilir (gerekirse bekler).
 *   read  : cizim bitene VE bekleyen SWAP gerceklesene kadar bekler, sonra
 *           1 bayt (GFX_STATUS) verir. SWAP'tan sonra okumak = "kare ekrana
 *           cikana kadar bekle" (kare hizini 60 Hz'e baglar).
 *   open  : ayni anda yalnizca bir kez acilabilir (-E_BUSY).
 *   close : metin moduna doner (GFX_MODE 0).
 *
 * FPGA GFX_TIMEOUT_MS icinde hazir olmazsa -E_IO.
 */
#ifndef GFXDEV_H
#define GFXDEV_H

#include <stdint.h>

#define GFX_CHUNK_MAX   120u    /* bir SPI cercevesinde en fazla bu kadar bayt (FIFO'nun yarisindan az) */
#define GFX_TIMEOUT_MS  250u    /* FIFO bosalmasi / SWAP icin en uzun bekleme */

int  gfxdev_open(uint32_t task);
void gfxdev_close(uint32_t task);
int  gfxdev_write(const void *buf, uint32_t n);
int  gfxdev_read(void *buf, uint32_t n);
int  gfxdev_owner(void);        /* /dev/gfx'i acik tutan gorev; kimse yoksa -1 */

/* buf'taki ilk komutun uzunlugu (1..8); gecersiz ya da yarimsa -E_INVAL. */
int  gfx_packet_len(const uint8_t *buf, uint32_t n);

#endif /* GFXDEV_H */
