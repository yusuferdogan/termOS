/*
 * ansi.h — ANSI kacis dizisi ayristiricisi (donanimdan bagimsiz; PC'de sinanir)
 *
 * Bayt akisini iki tur olaya cevirir:
 *   ANSI_CHAR : siradan bayt (yazdirilabilir karakter ya da \n, \r, \b, \t ...)
 *   ANSI_CSI  : tamamlanmis bir "ESC [ parametreler son-harf" dizisi
 *               ornek: ESC[31m -> final 'm', param[0] = 31
 *                      ESC[5;10H -> final 'H', param = {5, 10}
 *                      ESC[?25l -> final 'l', priv = 1, param[0] = 25
 * Dizinin ne ANLAMA geldigine burasi karar vermez; onu console.c yapar.
 */
#ifndef ANSI_H
#define ANSI_H

#include <stdint.h>

#define ANSI_MAX_PARAMS 4
#define ANSI_PARAM_MAX  999     /* daha buyuk sayilar buna kirpilir */
#define ANSI_ESC        0x1B

typedef enum { ANSI_NONE = 0, ANSI_CHAR, ANSI_CSI } ansi_event_t;

typedef struct {
    uint8_t  state;                     /* ic durum */
    uint8_t  ch;                        /* ANSI_CHAR: gelen bayt */
    uint8_t  final;                     /* ANSI_CSI: son harf */
    uint8_t  priv;                      /* ANSI_CSI: '?' var miydi */
    uint8_t  nparam;                    /* ANSI_CSI: parametre sayisi (0..ANSI_MAX_PARAMS) */
    uint16_t param[ANSI_MAX_PARAMS];    /* yazilmamis parametre 0'dir */
} ansi_t;

void         ansi_init(ansi_t *a);
ansi_event_t ansi_feed(ansi_t *a, uint8_t byte);

#endif /* ANSI_H */
