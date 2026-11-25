/*
 * fmt.c — sayi -> yazi cevirileri
 */
#include "fmt.h"

#define U32_MAX_DIGITS 10

uint32_t fmt_u32(uint32_t value, char *buf)
{
    char     tmp[U32_MAX_DIGITS];
    uint32_t n = 0;
    uint32_t len;

    do {
        tmp[n++] = (char)('0' + (value % 10u));
        value /= 10u;
    } while (value != 0u);
    len = n;
    while (n > 0u) {
        *buf++ = tmp[--n];
    }
    *buf = '\0';
    return len;
}

void fmt_u32_pad(uint32_t value, char *buf, uint32_t width, char pad)
{
    char     tmp[U32_MAX_DIGITS + 1];
    uint32_t len = fmt_u32(value, tmp);
    uint32_t i;

    if (len > width) {
        for (i = 0; i < width; i++) {
            buf[i] = '#';
        }
    } else {
        for (i = 0; i < width - len; i++) {
            buf[i] = pad;
        }
        for (uint32_t k = 0; k < len; k++) {
            buf[i + k] = tmp[k];
        }
    }
    buf[width] = '\0';
}

void fmt_hex8(uint8_t value, char *buf)
{
    static const char digits[] = "0123456789ABCDEF";

    buf[0] = '0';
    buf[1] = 'x';
    buf[2] = digits[value >> 4];
    buf[3] = digits[value & 0x0Fu];
    buf[4] = '\0';
}
