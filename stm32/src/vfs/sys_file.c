/*
 * sys_file.c — dosya sistemi cagrilarinin cekirdek tarafi
 *
 * kernel/svc.S'deki tablo buradaki k_sys_* fonksiyonlarini cagirir. Her biri:
 *   1. uygulamadan gelen isaretcileri denetler (k_user_range_ok; gecersizse
 *      -E_FAULT). Yollar once cekirdek yiginindaki bir tampona kopyalanir.
 *   2. calisan gorevin numarasiyla vfs.c'deki asil fonksiyonu cagirir.
 *
 * k_sys_exit: gorev biterken acik dosyalarini kapatir (yuvayi sonraki gorev
 * icin temiz birakir), sonra cekirdegin cikis yoluna gider.
 */
#include "fs_dev.h"
#include "kernel.h"
#include "tty.h"

void k_task_exit(void) __attribute__((noreturn));       /* kernel/task.S */

void fs_init(void)
{
    vfs_init();
    (void)vfs_mount("/dev", &devfs_ops, DEVFS_ROOT);
    (void)vfs_mount("/proc", &procfs_ops, PROCFS_ROOT);
    for (uint32_t t = 0; t < VFS_TASK_MAX; t++) {
        vfs_task_reset(t, CONSOLE_PATH);
    }
}

/* Uygulamanin verdigi yolu dst'ye (FS_PATH_MAX bayt) kopyalar; her bayt okunmadan
 * once adresi denetlenir. 0, -E_FAULT ya da -E_NAMETOOLONG. */
static int copy_path(char *dst, const char *src)
{
    for (uint32_t i = 0; i < FS_PATH_MAX; i++) {
        if (!k_user_range_ok((uint32_t)src + i, 1, 0)) {
            return -E_FAULT;
        }
        dst[i] = src[i];
        if (src[i] == '\0') {
            return 0;
        }
    }
    return -E_NAMETOOLONG;
}

void k_sys_exit(void)
{
    uint32_t task = os_current_id();

    vfs_task_reset(task, CONSOLE_PATH);
    k_task_exit();
}

int k_sys_open(const char *path, uint32_t flags)
{
    char kpath[FS_PATH_MAX];
    int  r = copy_path(kpath, path);

    return r < 0 ? r : vfs_open(os_current_id(), kpath, flags);
}

int k_sys_close(int fd)
{
    return vfs_close(os_current_id(), fd);
}

int k_sys_read(int fd, void *buf, uint32_t n)
{
    if (n != 0 && !k_user_range_ok((uint32_t)buf, n, 1)) {
        return -E_FAULT;
    }
    return vfs_read(os_current_id(), fd, buf, n);
}

int k_sys_write(int fd, const void *buf, uint32_t n)
{
    if (n != 0 && !k_user_range_ok((uint32_t)buf, n, 0)) {
        return -E_FAULT;
    }
    return vfs_write(os_current_id(), fd, buf, n);
}

int k_sys_lseek(int fd, int32_t off, uint32_t whence)
{
    return vfs_lseek(os_current_id(), fd, off, whence);
}

int k_sys_stat(const char *path, struct sys_stat *st)
{
    char kpath[FS_PATH_MAX];
    int  r = copy_path(kpath, path);

    if (r < 0) {
        return r;
    }
    if (!k_user_range_ok((uint32_t)st, sizeof *st, 1)) {
        return -E_FAULT;
    }
    return vfs_stat(os_current_id(), kpath, st);
}

int k_sys_readdir(int fd, struct sys_dirent *ent)
{
    if (!k_user_range_ok((uint32_t)ent, sizeof *ent, 1)) {
        return -E_FAULT;
    }
    return vfs_readdir(os_current_id(), fd, ent);
}

int k_sys_chdir(const char *path)
{
    char kpath[FS_PATH_MAX];
    int  r = copy_path(kpath, path);

    return r < 0 ? r : vfs_chdir(os_current_id(), kpath);
}

int k_sys_getcwd(char *buf, uint32_t n)
{
    if (n == 0 || !k_user_range_ok((uint32_t)buf, n, 1)) {
        return -E_FAULT;
    }
    return vfs_getcwd(os_current_id(), buf, n);
}

int k_sys_tty_mode(uint32_t mode)
{
    return tty_set_mode(mode);
}
