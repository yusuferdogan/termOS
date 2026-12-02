/*
 * sys_file.c — dosya sistemi cagrilarinin cekirdek tarafi
 *
 * kernel/svc.S'deki tablo buradaki k_sys_* fonksiyonlarini cagirir. Her biri:
 *   1. uygulamadan gelen isaretcileri denetler (k_user_range_ok; gecersizse
 *      -E_FAULT). Yollar once cekirdek yiginindaki bir tampona kopyalanir.
 *   2. dosya sistemi kilidini alir (fs_lock).
 *   3. calisan gorevin numarasiyla vfs.c'deki asil fonksiyonu cagirir.
 *
 * Kilit: TermFS goruntusu ve mount tablosu butun gorevlerin ortak verisidir;
 * iki gorev ayni anda blok ayirirsa bitmap bozulur. Bu yuzden dosya sistemi
 * cagrilari tek bir mutex'in icinde calisir. Tek istisna aygit dosyalarinda
 * (FS_TYPE_DEV) read / write: /dev/tty'den okumak tus gelene kadar bekler ve
 * kilidi tutarsa butun sistem dosya acamaz. Aygitlar kendi kilidini kullanir.
 *
 * TermFS goruntusu de burada durur: CCM RAM'in basinda 48 KB (.ccm_fs).
 * Acilista flash'taki son kayittan yuklenir (fs/persist.c); kayit yoksa formatlanir.
 */
#include "fs_dev.h"
#include "kernel.h"
#include "termfs.h"
#include "tty.h"

void k_task_exit(void) __attribute__((noreturn));       /* kernel/task.S */

static uint8_t termfs_image[TFS_IMAGE_SIZE] __attribute__((section(".ccm_fs"), aligned(8)));
static os_mutex_t fs_lock;

volatile uint32_t fs_init_error;        /* 0 = sorunsuz; degilse basarisiz adimin hata kodu */

void fs_lock_take(void)
{
    (void)os_mutex_lock(&fs_lock);
}

void fs_lock_give(void)
{
    (void)os_mutex_unlock(&fs_lock);
}

void *fs_image(void)
{
    return termfs_image;
}

void fs_init(uint32_t core_hz)
{
    int r;

    vfs_init();
    r = persist_load(termfs_image, core_hz);    /* flash'taki en yeni gecerli kayit */
    if (r < 0) {                                /* yok ya da bozuk: ilk acilis */
        termfs_format(termfs_image);
        r = termfs_mount(termfs_image);
        if (r == 0) {
            r = termfs_make_defaults();
        }
    }
    if (r == 0) {
        r = vfs_mount_root(&termfs_ops, TFS_ROOT_INO);
    }
    if (r == 0) {
        r = vfs_mount("/dev", &devfs_ops, DEVFS_ROOT);
    }
    if (r == 0) {
        r = vfs_mount("/proc", &procfs_ops, PROCFS_ROOT);
    }
    fs_init_error = (uint32_t)-r;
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

    (void)os_mutex_lock(&fs_lock);
    vfs_task_reset(task, CONSOLE_PATH);
    (void)os_mutex_unlock(&fs_lock);
    k_task_exit();
}

int k_sys_open(const char *path, uint32_t flags)
{
    char kpath[FS_PATH_MAX];
    int  r = copy_path(kpath, path);

    if (r == 0) {
        (void)os_mutex_lock(&fs_lock);
        r = vfs_open(os_current_id(), kpath, flags);
        (void)os_mutex_unlock(&fs_lock);
    }
    return r;
}

int k_sys_close(int fd)
{
    int r;

    (void)os_mutex_lock(&fs_lock);
    r = vfs_close(os_current_id(), fd);
    (void)os_mutex_unlock(&fs_lock);
    return r;
}

int k_sys_read(int fd, void *buf, uint32_t n)
{
    uint32_t task = os_current_id();
    int r;

    if (n != 0 && !k_user_range_ok((uint32_t)buf, n, 1)) {
        return -E_FAULT;
    }
    if (vfs_fd_type(task, fd) == FS_TYPE_DEV) {
        return vfs_read(task, fd, buf, n);      /* bekleyebilir: kilitsiz */
    }
    (void)os_mutex_lock(&fs_lock);
    r = vfs_read(task, fd, buf, n);
    (void)os_mutex_unlock(&fs_lock);
    return r;
}

int k_sys_write(int fd, const void *buf, uint32_t n)
{
    uint32_t task = os_current_id();
    int r;

    if (n != 0 && !k_user_range_ok((uint32_t)buf, n, 0)) {
        return -E_FAULT;
    }
    if (vfs_fd_type(task, fd) == FS_TYPE_DEV) {
        return vfs_write(task, fd, buf, n);
    }
    (void)os_mutex_lock(&fs_lock);
    r = vfs_write(task, fd, buf, n);
    (void)os_mutex_unlock(&fs_lock);
    return r;
}

int k_sys_lseek(int fd, int32_t off, uint32_t whence)
{
    int r;

    (void)os_mutex_lock(&fs_lock);
    r = vfs_lseek(os_current_id(), fd, off, whence);
    (void)os_mutex_unlock(&fs_lock);
    return r;
}

int k_sys_mkdir(const char *path)
{
    char kpath[FS_PATH_MAX];
    int  r = copy_path(kpath, path);

    if (r == 0) {
        (void)os_mutex_lock(&fs_lock);
        r = vfs_mkdir(os_current_id(), kpath);
        (void)os_mutex_unlock(&fs_lock);
    }
    return r;
}

int k_sys_unlink(const char *path)
{
    char kpath[FS_PATH_MAX];
    int  r = copy_path(kpath, path);

    if (r == 0) {
        (void)os_mutex_lock(&fs_lock);
        r = vfs_unlink(os_current_id(), kpath);
        (void)os_mutex_unlock(&fs_lock);
    }
    return r;
}

int k_sys_rename(const char *old_path, const char *new_path)
{
    /* static: iki yol + VFS'in kendi tamponlari gorev yiginina fazla gelir;
     * kilidin icinde kullanildiklari icin paylasilmalari guvenlidir */
    static char kold[FS_PATH_MAX];
    static char knew[FS_PATH_MAX];
    int r;

    (void)os_mutex_lock(&fs_lock);
    r = copy_path(kold, old_path);
    if (r == 0) {
        r = copy_path(knew, new_path);
    }
    if (r == 0) {
        r = vfs_rename(os_current_id(), kold, knew);
    }
    (void)os_mutex_unlock(&fs_lock);
    return r;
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
    (void)os_mutex_lock(&fs_lock);
    r = vfs_stat(os_current_id(), kpath, st);
    (void)os_mutex_unlock(&fs_lock);
    return r;
}

int k_sys_readdir(int fd, struct sys_dirent *ent)
{
    int r;

    if (!k_user_range_ok((uint32_t)ent, sizeof *ent, 1)) {
        return -E_FAULT;
    }
    (void)os_mutex_lock(&fs_lock);
    r = vfs_readdir(os_current_id(), fd, ent);
    (void)os_mutex_unlock(&fs_lock);
    return r;
}

int k_sys_chdir(const char *path)
{
    char kpath[FS_PATH_MAX];
    int  r = copy_path(kpath, path);

    if (r == 0) {
        (void)os_mutex_lock(&fs_lock);
        r = vfs_chdir(os_current_id(), kpath);
        (void)os_mutex_unlock(&fs_lock);
    }
    return r;
}

int k_sys_getcwd(char *buf, uint32_t n)
{
    if (n == 0 || !k_user_range_ok((uint32_t)buf, n, 1)) {
        return -E_FAULT;
    }
    return vfs_getcwd(os_current_id(), buf, n);         /* yalnizca gorevin kendi verisi */
}

int k_sys_sync(void)
{
    return fs_sync();                   /* 0 yazildi, 1 degisiklik yoktu, -E_IO */
}

int k_sys_tty_mode(uint32_t mode)
{
    return tty_set_mode(mode);
}

int k_sys_poll(int fd, uint32_t timeout_ms)
{
    return vfs_poll(os_current_id(), fd, timeout_ms);   /* bekleyebilir: kilitsiz (k_sys_read gibi) */
}
