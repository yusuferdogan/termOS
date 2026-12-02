/*
 * syscall.h — sistem cagrilari (kullanici tarafi; govdeler lib/syscall.S)
 *
 * Uygulamalar cekirdege yalnizca bu fonksiyonlarla girer. Basarisizlikta
 * negatif hata kodu doner (-E_NOSYS, -E_BADF, -E_FAULT, -E_INVAL;
 * kernel_layout.h). Dosya cagrilari (open, close, ...) Asama 8-10'da gelecek;
 * simdilik -E_NOSYS dondururler.
 */
#ifndef SYSCALL_H
#define SYSCALL_H

#include <stdint.h>
#include "kernel_layout.h"

void     sys_exit(void) __attribute__((noreturn));
int      sys_sleep(uint32_t ms);
int      sys_yield(void);
int      sys_getpid(void);
int      sys_open(const char *path, uint32_t flags);
int      sys_close(int fd);
int      sys_read(int fd, void *buf, uint32_t n);          /* okunan bayt sayisi */
int      sys_write(int fd, const void *buf, uint32_t n);   /* yazilan bayt sayisi */
int      sys_tty_mode(uint32_t mode);                      /* TTY_MODE_* */
uint32_t sys_uptime_ms(void);

#endif /* SYSCALL_H */
