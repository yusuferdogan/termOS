/*
 * ansi.c — ANSI kacis dizisi ayristiricisi (bkz. ansi.h)
 *
 * Uc durumlu bir makine:
 *   GROUND --ESC--> ESC --'['--> CSI --son harf (0x40..0x7E)--> GROUND
 * Taninmayan "ESC x" dizileri sessizce yutulur. CSI icinde beklenmeyen bir
 * kontrol karakteri (ornegin \n) gelirse dizi iptal edilir ve karakter
 * siradan karakter olarak verilir (yarim kalmis bir dizi ekrani kilitlemez).
 */
#include "ansi.h"

enum { ST_GROUND = 0, ST_ESC, ST_CSI };

#define CSI_FINAL_FIRST 0x40
#define CSI_FINAL_LAST  0x7E
#define FIRST_PRINTABLE 0x20

void ansi_init(ansi_t *a)
{
    a->state = ST_GROUND;
    a->ch = 0;
    a->final = 0;
    a->priv = 0;
    a->nparam = 0;
    for (uint32_t i = 0; i < ANSI_MAX_PARAMS; i++) {
        a->param[i] = 0;
    }
}

static void csi_begin(ansi_t *a)
{
    a->state = ST_CSI;
    a->priv = 0;
    a->nparam = 0;
    for (uint32_t i = 0; i < ANSI_MAX_PARAMS; i++) {
        a->param[i] = 0;
    }
}

ansi_event_t ansi_feed(ansi_t *a, uint8_t byte)
{
    switch (a->state) {
    case ST_ESC:
        if (byte == '[') {
            csi_begin(a);
        } else if (byte != ANSI_ESC) {
            a->state = ST_GROUND;       /* taninmayan dizi: yut */
        }
        return ANSI_NONE;

    case ST_CSI:
        if (byte >= '0' && byte <= '9') {
            if (a->nparam == 0) {
                a->nparam = 1;
            }
            if (a->nparam <= ANSI_MAX_PARAMS) {
                uint32_t v = (uint32_t)a->param[a->nparam - 1] * 10u + (uint32_t)(byte - '0');

                a->param[a->nparam - 1] = (uint16_t)(v > ANSI_PARAM_MAX ? ANSI_PARAM_MAX : v);
            }
            return ANSI_NONE;
        }
        if (byte == ';') {
            if (a->nparam == 0) {
                a->nparam = 1;          /* "ESC[;5H": ilk parametre bos */
            }
            if (a->nparam <= ANSI_MAX_PARAMS) {
                a->nparam++;            /* ANSI_MAX_PARAMS + 1 = "fazlasi, yok say" */
            }
            return ANSI_NONE;
        }
        if (byte == '?' && a->nparam == 0) {
            a->priv = 1;
            return ANSI_NONE;
        }
        if (byte == ANSI_ESC) {
            a->state = ST_ESC;          /* yarim dizi: yenisi basliyor */
            return ANSI_NONE;
        }
        a->state = ST_GROUND;
        if (byte >= CSI_FINAL_FIRST && byte <= CSI_FINAL_LAST) {
            if (a->nparam > ANSI_MAX_PARAMS) {
                a->nparam = ANSI_MAX_PARAMS;
            }
            a->final = byte;
            return ANSI_CSI;
        }
        if (byte < FIRST_PRINTABLE) {
            a->ch = byte;               /* dizi iptal; kontrol karakteri islenir */
            return ANSI_CHAR;
        }
        return ANSI_NONE;               /* beklenmeyen ara bayt: diziyi at */

    default:
        if (byte == ANSI_ESC) {
            a->state = ST_ESC;
            return ANSI_NONE;
        }
        a->ch = byte;
        return ANSI_CHAR;
    }
}
