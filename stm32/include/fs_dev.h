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

/* VFS'i kurar, TermFS'i formatlayip kok yapar, devfs ve procfs'i mount eder, gorev tablolarini sifirlar
 * (fd 0-2 = /dev/tty). tty_init'ten sonra, os_start'tan once cagrilir. */
void fs_init(void);

/* Ortak yardimci: sabit bir metnin [off, off + n) dilimini buf'a kopyalar. */
int  fs_read_slice(const char *text, uint32_t len, uint32_t off, void *buf, uint32_t n);

#endif /* FS_DEV_H */
