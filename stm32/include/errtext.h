/*
 * errtext.h — hata kodu -> okunur ileti (lib/errtext.c); shell ve editor kullanir
 */
#ifndef ERRTEXT_H
#define ERRTEXT_H

/* err: negatif hata kodu (-E_*). Bilinmeyen kod icin "hata". */
const char *err_text(int err);

#endif /* ERRTEXT_H */
