/*
 * edit.h — tam ekran metin editoru (apps/edit.c)
 *
 * Shell gibi ayricaliksiz bir uygulamadir: yalnizca sistem cagrilarini kullanir,
 * bu yuzden PC'de de sinanir (tests/test_edit.c).
 */
#ifndef EDIT_H
#define EDIT_H

#include <stdint.h>

#define EDIT_CAP        6144u   /* tampon = TermFS'in en buyuk dosyasi (12 blok x 512) */
#define EDIT_COLS       80u
#define EDIT_TEXT_ROWS  28u     /* ekran satiri 2..29; 1 baslik, 30 kisayol / ileti satiri */
#define EDIT_TAB        4u      /* Tab: bu sayinin katina kadar bosluk ekler */
#define EDIT_HSCROLL    20u     /* uzun satirda yatay kaydirma adimi */

/* Dosyayi acar (yoksa bos baslar, ilk kayitta olusur), kullanici cikana kadar
 * calisir. tty ham kipte olmalidir. 0 ya da negatif hata kodu (acilamadiysa;
 * ileti basmaz, ekrana dokunmaz). Cikista ekrani temizler. */
int edit_main(const char *path);

#endif /* EDIT_H */
