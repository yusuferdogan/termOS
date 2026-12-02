/*
 * cube.h — donen 3B kup (apps/cube.c)
 */
#ifndef CUBE_H
#define CUBE_H

#include <stdint.h>

#define CUBE_PKT_MAX    104u    /* GFX_CLEAR + 12 ucgen + SWAP = 2 + 96 + 1 */
#define CUBE_FOCAL      150.0f  /* izdusum olcegi (piksel) */
#define CUBE_DIST       5.0f    /* kamera - kup merkezi uzakligi */
#define CUBE_STEP       0.01f   /* ok tusu basina hiz degisimi (radyan / kare) */
#define CUBE_SPEED_MAX  0.20f
#define CUBE_SPEED_X0   0.02f   /* baslangic hizlari (radyan / kare) */
#define CUBE_SPEED_Y0   0.03f

typedef struct {
    int16_t x, y;
} cube_pt_t;

/* -pi..pi araliginda sinus / kosinus (polinomla; libm yok). */
float cube_sin(float x);
float cube_cos(float x);

/* Kupun 8 kosesini X ekseni etrafinda ax, Y ekseni etrafinda ay radyan dondurur
 * ve ekrana (160 x 120) izdusurur. */
void cube_project(float ax, float ay, cube_pt_t out[8]);

/* Bir karenin grafik paketini uretir: GFX_CLEAR, yuzler (dolu: gorunen yuz basina
 * 2 TRI; wire != 0: 12 LINE), SWAP. Donus: paket boyu (<= CUBE_PKT_MAX). */
uint32_t cube_build(float ax, float ay, int wire, uint8_t *pkt);

/* Tam ekran calisir; q / Esc / Ctrl+C ile cikar. wire != 0: tel kafes baslar.
 * 0 doner; /dev/gfx acilamaz ya da FPGA cevap vermezse negatif hata kodu. */
int cube_main(int wire);

/* Ekran koruyucu: shell isteminde CUBE_SAVER_MS boyunca tusa basilmazsa cagrilir.
 * Kupu yalnizca grafik katmaninda gosterir; metin ekranina dokunmaz. Ilk tusta
 * doner (tus tuketilir, shell'e gitmez). Donus cube_main gibi. */
#define CUBE_SAVER_MS   60000u
int cube_saver(void);

#endif /* CUBE_H */
