/*
 * snake.h — yilan oyunu (apps/snake.c; yalnizca sistem cagrilari, PC'de sinanir)
 *
 * Oyun mantigi (snake_init / snake_turn / snake_step) ekrandan bagimsizdir;
 * snake_main bunu tty'ye (ANSI) ve klavyeye baglar.
 */
#ifndef SNAKE_APP_H
#define SNAKE_APP_H

#include <stdint.h>

/* Oyun alani: ekranda bir hucre 2 sutun x 1 satir (16 x 16 piksel, kare).
 * Ekran: satir 1 baslik, satir 2..29 cerceve, satir 30 ileti. */
#define SNAKE_W             38u
#define SNAKE_H             26u
#define SNAKE_CELLS         (SNAKE_W * SNAKE_H)
#define SNAKE_START_LEN     3u
#define SNAKE_NONE          0xFFFFu     /* "hucre yok" */

#define SNAKE_PERIOD_MS     150u        /* baslangicta bir adimin suresi */
#define SNAKE_PERIOD_STEP   3u          /* her yemde bu kadar kisalir */
#define SNAKE_PERIOD_MIN    60u

/* yonler: karsit yon = yon ^ 2 */
#define SNAKE_UP            0u
#define SNAKE_RIGHT         1u
#define SNAKE_DOWN          2u
#define SNAKE_LEFT          3u

/* snake_step donusleri */
#define SNAKE_MOVE          0           /* bir hucre ilerledi */
#define SNAKE_EAT           1           /* yem yedi: uzadi, yeni yem kondu */
#define SNAKE_DEAD          2           /* duvara ya da kendine carpti (durum degismez) */
#define SNAKE_WIN           3           /* alan doldu */

typedef struct {
    uint16_t body[SNAKE_CELLS];         /* dairesel: hucre numaralari (y * SNAKE_W + x) */
    uint8_t  used[SNAKE_CELLS];         /* hucrede yilan var mi */
    uint32_t head;                      /* basin body icindeki yeri */
    uint32_t len;
    uint16_t food;
    uint16_t erased;                    /* son adimda bosalan kuyruk hucresi ya da SNAKE_NONE */
    uint8_t  dir;                       /* siradaki adimin yonu */
    uint8_t  moved;                     /* son atilan adimin yonu */
    uint32_t score;
    uint32_t rng;
} snake_t;

/* Yilani alanin ortasina koyar (saga bakar), ilk yemi yerlestirir. */
void snake_init(snake_t *s, uint32_t seed);
/* Yonu degistirir. Son adimin tersi kabul edilmez (yilan kendi ustune donemez). 1: kabul. */
int  snake_turn(snake_t *s, uint32_t dir);
int  snake_step(snake_t *s);
uint16_t snake_head(const snake_t *s);
uint32_t snake_period(uint32_t score);

/* Tam ekran calisir; q / Esc / Ctrl+C ile cikar. Hep 0 doner. */
int snake_main(void);

#endif /* SNAKE_APP_H */
