/*
 * vfs.h — sanal dosya sistemi (vfs/vfs.c; donanimdan bagimsiz, PC'de sinanir)
 *
 * VFS uc is yapar:
 *   1. Yol cozumleme: "../proc/./uptime" gibi bir yolu, gorevin calisma dizinine
 *      gore, "/proc/uptime" bicimine getirir (vfs_normalize).
 *   2. Mount tablosu: yolun hangi dosya sistemine ait oldugunu bulur ("/dev/..."
 *      -> devfs, "/proc/..." -> procfs, gerisi -> "/") ve kalan adlari o dosya
 *      sisteminin lookup fonksiyonuyla tek tek cozer.
 *   3. fd tablolari: her gorevin FS_FD_MAX acik dosyasi (hangi dosya, kacinci
 *      bayt, hangi kiple acildi) ve calisma dizini.
 *
 * Her dosya sistemi bir vfs_ops tablosu doldurur; dosyalarini kendi sectigi
 * 32 bitlik numaralarla (ino) tanitir. Desteklemedigi islemin isaretcisi 0 olur
 * (yazma / olusturma islemleri icin VFS -E_ROFS dondurur).
 * Butun fonksiyonlar 0 / pozitif (basari) ya da negatif hata kodu (-E_*) dondurur.
 *
 * "task" argumani gorev numarasidir (0..VFS_TASK_MAX-1). Bir gorevin tablosuna
 * yalnizca o gorev dokundugu icin VFS kilit kullanmaz.
 */
#ifndef VFS_H
#define VFS_H

#include <stdint.h>
#include "fs_types.h"
#include "kernel_layout.h"

#define VFS_TASK_MAX    OS_MAX_TASKS
#define VFS_MOUNT_MAX   4

typedef struct vfs_ops {
    /* dir klasorunde name adli girdiyi bulur */
    int (*lookup)(uint32_t dir, const char *name, uint32_t *ino);
    /* off'tan baslayarak en fazla n bayt; okunan / yazilan bayt sayisi */
    int (*read)(uint32_t ino, uint32_t off, void *buf, uint32_t n);
    int (*write)(uint32_t ino, uint32_t off, const void *buf, uint32_t n);
    int (*truncate)(uint32_t ino);
    /* klasorun index'inci girdisi; girdi kalmadiysa -E_NOENT */
    int (*readdir)(uint32_t dir, uint32_t index, struct sys_dirent *ent);
    int (*stat)(uint32_t ino, struct sys_stat *st);
    /* dir klasorunde bos bir dosya / klasor olusturur; ad varsa -E_EXIST */
    int (*create)(uint32_t dir, const char *name, uint32_t *ino);
    int (*mkdir)(uint32_t dir, const char *name);
    /* dosyayi ya da BOS klasoru siler */
    int (*unlink)(uint32_t dir, const char *name);
    /* ayni dosya sistemi icinde tasir / yeniden adlandirir; hedef varsa -E_EXIST */
    int (*rename)(uint32_t old_dir, const char *old_name, uint32_t new_dir, const char *new_name);
    /* aygit: okunacak veri gelene kadar en fazla timeout_ms bekler; 1 hazir, 0 sure doldu (0 = yok: hep hazir) */
    int (*poll)(uint32_t ino, uint32_t timeout_ms);
    /* aygit: acilirken / kapanirken haber verilir (0 = yok). open negatif donerse dosya acilmaz. */
    int  (*open)(uint32_t ino, uint32_t task);
    void (*close)(uint32_t ino, uint32_t task);
} vfs_ops_t;

void vfs_init(void);                    /* mount tablosunu bosaltir, "/" yi kurar, gorevleri sifirlar */
int  vfs_mount_root(const vfs_ops_t *ops, uint32_t root_ino);          /* "/" yi bu dosya sistemi yapar */
int  vfs_mount(const char *prefix, const vfs_ops_t *ops, uint32_t root_ino);    /* "/dev" gibi tek duzeyli */
/* Gorevin tablosunu sifirlar: cwd = "/", fd 0-2 = console_path (0 ise hepsi kapali). */
void vfs_task_reset(uint32_t task, const char *console_path);

int  vfs_open(uint32_t task, const char *path, uint32_t flags);        /* fd */
int  vfs_close(uint32_t task, int fd);
int  vfs_read(uint32_t task, int fd, void *buf, uint32_t n);
int  vfs_write(uint32_t task, int fd, const void *buf, uint32_t n);
int  vfs_lseek(uint32_t task, int fd, int32_t off, uint32_t whence);    /* yeni konum */
int  vfs_readdir(uint32_t task, int fd, struct sys_dirent *ent);        /* 1 girdi okundu, 0 bitti */
int  vfs_stat(uint32_t task, const char *path, struct sys_stat *st);
int  vfs_mkdir(uint32_t task, const char *path);
int  vfs_unlink(uint32_t task, const char *path);                       /* acik dosya silinmez: -E_BUSY */
int  vfs_rename(uint32_t task, const char *old_path, const char *new_path);
int  vfs_fd_type(uint32_t task, int fd);                                /* FS_TYPE_* ya da -E_BADF */
int  vfs_poll(uint32_t task, int fd, uint32_t timeout_ms);              /* 1 okunabilir, 0 sure doldu; dosyalar hep 1 */
int  vfs_chdir(uint32_t task, const char *path);
int  vfs_getcwd(uint32_t task, char *buf, uint32_t n);                  /* yolun boyu */

/* cwd'ye gore path'i mutlak ve sade hale getirir; out en az FS_PATH_MAX bayt. */
int  vfs_normalize(const char *cwd, const char *path, char *out);

#endif /* VFS_H */
