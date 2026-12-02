/*
 * syscall.h — sistem cagrilari (kullanici tarafi; govdeler lib/syscall.S)
 *
 * Uygulamalar cekirdege yalnizca bu fonksiyonlarla girer. Basarisizlikta
 * negatif hata kodu doner (-E_NOSYS, -E_BADF, -E_FAULT, -E_INVAL;
 * kernel_layout.h). fd 0, 1, 2 her gorevde /dev/tty'ye acik baslar.
 * sync (Asama 10) simdilik -E_NOSYS dondurur.
 */
#ifndef SYSCALL_H
#define SYSCALL_H

#include <stdint.h>
#include "fs_types.h"
#include "kernel_layout.h"

void     sys_exit(void) __attribute__((noreturn));
int      sys_sleep(uint32_t ms);
int      sys_yield(void);
int      sys_getpid(void);
int      sys_open(const char *path, uint32_t flags);
int      sys_close(int fd);
int      sys_read(int fd, void *buf, uint32_t n);          /* okunan bayt sayisi */
int      sys_write(int fd, const void *buf, uint32_t n);   /* yazilan bayt sayisi */
int      sys_lseek(int fd, int32_t off, uint32_t whence);  /* yeni konum */
int      sys_mkdir(const char *path);
int      sys_unlink(const char *path);                     /* dosya ya da bos klasor */
int      sys_rename(const char *old_path, const char *new_path);   /* hedef varsa -E_EXIST */
int      sys_sync(void);                                   /* Asama 10; simdilik -E_NOSYS */
int      sys_stat(const char *path, struct sys_stat *st);
int      sys_readdir(int fd, struct sys_dirent *ent);      /* 1 = girdi okundu, 0 = klasor bitti */
int      sys_chdir(const char *path);
int      sys_getcwd(char *buf, uint32_t n);                /* yolun boyu */
int      sys_tty_mode(uint32_t mode);                      /* TTY_MODE_* */
uint32_t sys_uptime_ms(void);

#endif /* SYSCALL_H */
