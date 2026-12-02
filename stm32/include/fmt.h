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

/* ---- yazi biriktirici: sabit boylu bir tampona parca parca yazi ekler ----
 * Tampon dolunca fazlasi sessizce atilir (tasma olmaz); len hep cap'ten kucuktur. */
typedef struct {
    char    *buf;
    uint32_t cap;
    uint32_t len;
} strbuf_t;

void sb_init(strbuf_t *sb, char *buf, uint32_t cap);
void sb_putc(strbuf_t *sb, char c);
void sb_puts(strbuf_t *sb, const char *s);
void sb_u32(strbuf_t *sb, uint32_t value);
void sb_u32_pad(strbuf_t *sb, uint32_t value, uint32_t width, char pad);   /* saga yasli */
void sb_field(strbuf_t *sb, const char *s, uint32_t width);                /* sola yasli, boslukla doldurur */

#endif /* FMT_H */
