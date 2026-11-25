/*
 * fmt.h — sayi -> yazi cevirileri (malloc ve printf yok)
 */
#ifndef FMT_H
#define FMT_H

#include <stdint.h>

/* Onluk yazar, sonuna 0 koyar. buf en az 11 bayt. Donus: yazilan karakter sayisi. */
uint32_t fmt_u32(uint32_t value, char *buf);

/* Onluk yazar, saga yaslar, soldan pad ile width karaktere tamamlar; sonuna 0 koyar.
 * Sayi sigmazsa width kadar '#' yazar. buf en az width + 1 bayt. */
void fmt_u32_pad(uint32_t value, char *buf, uint32_t width, char pad);

/* "0xNN" yazar. buf en az 5 bayt. */
void fmt_hex8(uint8_t value, char *buf);

#endif /* FMT_H */
