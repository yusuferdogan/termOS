/*
 * fs_dev.h — kartta calisan dosya sistemleri (vfs/devfs.c, vfs/procfs.c) ve
 * dosya sistemi cagrilarinin cekirdek tarafi (vfs/sys_file.c)
 */
#ifndef FS_DEV_H
#define FS_DEV_H

#include "vfs.h"

#define DEVFS_ROOT      0
#define PROCFS_ROOT     0
#define CONSOLE_PATH    "/dev/tty"

extern const vfs_ops_t devfs_ops;       /* /dev : tty, null, led_green|orange|red|blue */
extern const vfs_ops_t procfs_ops;      /* /proc: tasks, uptime, meminfo, fs (salt okunur) */
extern volatile uint32_t fs_init_error; /* 0 = dosya sistemi sorunsuz kuruldu */

/* VFS'i kurar; TermFS'i flash'taki son kayittan yukler (yoksa formatlar), kok yapar;
 * devfs ve procfs'i mount eder, gorev tablolarini sifirlar
 * (fd 0-2 = /dev/tty). tty_init'ten sonra, os_start'tan once cagrilir. */
void fs_init(uint32_t core_hz);

/* ---- kalici kayit (fs/persist.c) ---- */
typedef struct {
    uint32_t loaded;            /* acilista flash'tan yuklendi mi (0: yeni formatlandi) */
    int      slot;              /* gecerli en yeni kaydin yuvasi (-1: kayit yok) */
    uint32_t seq;               /* onun sira numarasi */
    uint32_t dirty;             /* goruntu son kayittan beri degisti mi */
    uint32_t writes;            /* bu acilistan beri flash'a yazilan kayit sayisi */
    uint32_t errors;
    uint32_t last_ms;           /* son kaydin suresi (silme + yazma + dogrulama) */
    int      last_result;       /* son fs_sync sonucu */
} persist_stats_t;

int   persist_load(void *image, uint32_t core_hz);     /* 0 yuklendi, -E_NOENT kayit yok */
void  persist_get(persist_stats_t *out);
int   fs_sync(void);            /* 0 yazildi, 1 degisiklik yoktu, -E_IO yazilamadi */
void  sync_task(void *arg);     /* otomatik kayit gorevi (ayricalikli) */

/* vfs/sys_file.c */
void  fs_lock_take(void);
void  fs_lock_give(void);
void *fs_image(void);

/* Ortak yardimci: sabit bir metnin [off, off + n) dilimini buf'a kopyalar. */
int  fs_read_slice(const char *text, uint32_t len, uint32_t off, void *buf, uint32_t n);

#endif /* FS_DEV_H */
