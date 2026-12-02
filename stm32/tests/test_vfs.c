/*
 * test_vfs.c — VFS cekirdeginin (vfs/vfs.c) PC'de calisan birim testleri
 *
 * Sahte bir dosya sistemi ("/mnt", bellekte uc dosya ve bir alt klasor) ve
 * ayni dosyalari salt okunur sunan ikinci bir mount ("/ro") kullanilir:
 *
 *   /mnt/a.txt        dosya (ino 1)
 *   /mnt/sub/         klasor (ino 2)
 *   /mnt/sub/b.txt    dosya (ino 3)
 *   /mnt/dev0         aygit (ino 4): okuyunca hep 'X', konum tutmaz
 *
 * Calistirma: stm32 klasorunde "make test".
 */
#include <stdio.h>
#include <string.h>
#include "vfs.h"

static int checks;
static int failures;

#define CHECK(cond) \
    do { checks++; if (!(cond)) { failures++; \
         printf("  FAIL %s:%d  %s\n", __FILE__, __LINE__, #cond); } } while (0)

/* ---------------------------------------------------------------- sahte FS */
#define FILE_CAP 64
enum { INO_ROOT = 0, INO_A, INO_SUB, INO_B, INO_DEV, INO_COUNT };

static char     f_data[INO_COUNT][FILE_CAP];
static uint32_t f_size[INO_COUNT];
static int      n_truncate;
static int      dev_written;
static uint32_t dev_last_off;   /* aygita son yazmada verilen konum */

static int fk_type(uint32_t ino)
{
    if (ino == INO_ROOT || ino == INO_SUB) {
        return FS_TYPE_DIR;
    }
    return ino == INO_DEV ? FS_TYPE_DEV : FS_TYPE_FILE;
}

static int fk_lookup(uint32_t dir, const char *name, uint32_t *ino)
{
    if (dir == INO_ROOT && strcmp(name, "a.txt") == 0) { *ino = INO_A;   return 0; }
    if (dir == INO_ROOT && strcmp(name, "sub") == 0)   { *ino = INO_SUB; return 0; }
    if (dir == INO_ROOT && strcmp(name, "dev0") == 0)  { *ino = INO_DEV; return 0; }
    if (dir == INO_SUB  && strcmp(name, "b.txt") == 0) { *ino = INO_B;   return 0; }
    return -E_NOENT;
}

static int fk_read(uint32_t ino, uint32_t off, void *buf, uint32_t n)
{
    uint32_t count = 0;

    if (ino == INO_DEV) {
        *(char *)buf = 'X';
        return 1;
    }
    while (off + count < f_size[ino] && count < n) {
        ((char *)buf)[count] = f_data[ino][off + count];
        count++;
    }
    return (int)count;
}

static int fk_write(uint32_t ino, uint32_t off, const void *buf, uint32_t n)
{
    if (ino == INO_DEV) {
        dev_written += (int)n;
        dev_last_off = off;
        return (int)n;
    }
    if (off + n > FILE_CAP) {
        return -E_INVAL;
    }
    memcpy(f_data[ino] + off, buf, n);
    if (off + n > f_size[ino]) {
        f_size[ino] = off + n;
    }
    return (int)n;
}

static int fk_truncate(uint32_t ino)
{
    n_truncate++;
    f_size[ino] = 0;
    return 0;
}

static int fk_readdir(uint32_t dir, uint32_t index, struct sys_dirent *ent)
{
    static const char *const root_names[] = { "a.txt", "sub", "dev0" };
    static const uint8_t root_types[] = { FS_TYPE_FILE, FS_TYPE_DIR, FS_TYPE_DEV };

    if (dir == INO_ROOT && index < 3) {
        ent->type = root_types[index];
        strcpy(ent->name, root_names[index]);
        return 0;
    }
    if (dir == INO_SUB && index == 0) {
        ent->type = FS_TYPE_FILE;
        strcpy(ent->name, "b.txt");
        return 0;
    }
    return -E_NOENT;
}

static int fk_stat(uint32_t ino, struct sys_stat *st)
{
    if (ino >= INO_COUNT) {
        return -E_NOENT;
    }
    st->type = (uint8_t)fk_type(ino);
    st->size = fk_type(ino) == FS_TYPE_FILE ? f_size[ino] : 0;
    return 0;
}

static const vfs_ops_t fake_ops = {
    .lookup = fk_lookup, .read = fk_read, .write = fk_write, .truncate = fk_truncate,
    .readdir = fk_readdir, .stat = fk_stat,
};
static const vfs_ops_t ro_ops = {
    .lookup = fk_lookup, .read = fk_read, .readdir = fk_readdir, .stat = fk_stat,
};

static void setup(void)
{
    memset(f_data, 0, sizeof f_data);
    memset(f_size, 0, sizeof f_size);
    memcpy(f_data[INO_A], "merhaba dunya", 13);
    f_size[INO_A] = 13;
    memcpy(f_data[INO_B], "ikinci", 6);
    f_size[INO_B] = 6;
    n_truncate = 0;
    dev_written = 0;
    vfs_init();
    CHECK(vfs_mount("/mnt", &fake_ops, INO_ROOT) == 0);
    CHECK(vfs_mount("/ro", &ro_ops, INO_ROOT) == 0);
}

/* ---------------------------------------------------------------- testler */
static const char *norm(const char *cwd, const char *path)
{
    static char out[FS_PATH_MAX];
    int r = vfs_normalize(cwd, path, out);

    if (r < 0) {
        snprintf(out, sizeof out, "E%d", -r);
    }
    return out;
}

static void test_normalize(void)
{
    char long_name[FS_NAME_MAX + 3];
    char long_path[FS_PATH_MAX * 2];
    char out[FS_PATH_MAX];
    uint32_t n = 0;

    printf("yol sadelestirme\n");
    CHECK(strcmp(norm("/", "/"), "/") == 0);
    CHECK(strcmp(norm("/", "/a/b"), "/a/b") == 0);
    CHECK(strcmp(norm("/x", "/a/b"), "/a/b") == 0);            /* mutlak yol cwd'ye bakmaz */
    CHECK(strcmp(norm("/x", "a/b"), "/x/a/b") == 0);           /* goreli */
    CHECK(strcmp(norm("/", "a"), "/a") == 0);
    CHECK(strcmp(norm("/x/y", "."), "/x/y") == 0);
    CHECK(strcmp(norm("/x/y", ".."), "/x") == 0);
    CHECK(strcmp(norm("/x/y", "../.."), "/") == 0);
    CHECK(strcmp(norm("/x/y", "../../../.."), "/") == 0);      /* kokun ustu yine kok */
    CHECK(strcmp(norm("/", ".."), "/") == 0);
    CHECK(strcmp(norm("/x", "./a/./b/"), "/x/a/b") == 0);
    CHECK(strcmp(norm("/x", "a//b///c"), "/x/a/b/c") == 0);
    CHECK(strcmp(norm("/x", "/a/../b/./c/.."), "/b") == 0);
    CHECK(strcmp(norm("/x/y", "../z"), "/x/z") == 0);
    CHECK(strcmp(norm("/x", "..a"), "/x/..a") == 0);           /* "..a" siradan bir ad */
    CHECK(strcmp(norm("/x", "..."), "/x/...") == 0);
    CHECK(strcmp(norm("/x", ".a"), "/x/.a") == 0);
    CHECK(strcmp(norm("/", "///"), "/") == 0);
    CHECK(strcmp(norm("/x", ""), "E2") == 0);                  /* bos yol: -E_NOENT */

    memset(long_name, 'n', sizeof long_name);
    long_name[FS_NAME_MAX] = '\0';                             /* tam sinirda: gecerli */
    CHECK(vfs_normalize("/", long_name, out) == 0 && strlen(out) == FS_NAME_MAX + 1);
    long_name[FS_NAME_MAX] = 'n';
    long_name[FS_NAME_MAX + 1] = '\0';                         /* bir fazlasi */
    CHECK(vfs_normalize("/", long_name, out) == -E_NAMETOOLONG);

    while (n + 3 < sizeof long_path) {                         /* cok uzun yol */
        long_path[n++] = '/';
        long_path[n++] = 'd';
    }
    long_path[n] = '\0';
    CHECK(vfs_normalize("/", long_path, out) == -E_NAMETOOLONG);
    /* sinira kadar dolu: FS_PATH_MAX - 1 karakter sigar */
    n = 0;
    while (n < FS_PATH_MAX - 2) {
        long_path[n++] = '/';
        long_path[n++] = 'd';
    }
    long_path[n] = '\0';
    CHECK(vfs_normalize("/", long_path, out) == 0 && strlen(out) == FS_PATH_MAX - 2);
    /* tam sinir: 127 karakter sigar (128. bayt sondaki 0), 128 karakter sigmaz */
    strcpy(long_path, "/dd");
    for (n = 3; n < FS_PATH_MAX - 1; n += 2) {
        strcpy(long_path + n, "/d");
    }
    CHECK(strlen(long_path) == FS_PATH_MAX - 1);
    CHECK(vfs_normalize("/", long_path, out) == 0 && strlen(out) == FS_PATH_MAX - 1);
    strcpy(long_path + n, "e");
    CHECK(vfs_normalize("/", long_path, out) == -E_NAMETOOLONG);
    /* ".." ile kisalan uzun yol sigar */
    CHECK(strcmp(norm("/", "/a/b/c/d/e/f/../../../../../.."), "/") == 0);
}

static void test_mount_resolve(void)
{
    struct sys_stat st;
    struct sys_dirent ent;
    int fd;

    printf("mount ve yol cozumleme\n");
    setup();
    CHECK(vfs_mount("/mnt", &fake_ops, 0) == -E_INVAL);        /* ayni yer */
    CHECK(vfs_mount("mnt2", &fake_ops, 0) == -E_INVAL);        /* "/" ile baslamali */
    CHECK(vfs_mount("/a/b", &fake_ops, 0) == -E_INVAL);        /* tek duzey */
    CHECK(vfs_mount("/", &fake_ops, 0) == -E_INVAL);
    CHECK(vfs_mount("/m3", &fake_ops, 0) == 0);
    CHECK(vfs_mount("/m4", &fake_ops, 0) == -E_NOMEM);         /* tablo doldu (kok + 3) */

    CHECK(vfs_stat(0, "/", &st) == 0 && st.type == FS_TYPE_DIR);
    CHECK(vfs_stat(0, "/mnt", &st) == 0 && st.type == FS_TYPE_DIR);
    CHECK(vfs_stat(0, "/mnt/", &st) == 0 && st.type == FS_TYPE_DIR);
    CHECK(vfs_stat(0, "/mnt/a.txt", &st) == 0 && st.type == FS_TYPE_FILE && st.size == 13);
    CHECK(vfs_stat(0, "/mnt/sub/b.txt", &st) == 0 && st.size == 6);
    CHECK(vfs_stat(0, "/mnt/sub/../a.txt", &st) == 0 && st.size == 13);
    CHECK(vfs_stat(0, "/mnt/dev0", &st) == 0 && st.type == FS_TYPE_DEV);
    CHECK(vfs_stat(0, "/mnt/yok", &st) == -E_NOENT);
    CHECK(vfs_stat(0, "/yok", &st) == -E_NOENT);
    CHECK(vfs_stat(0, "/mntx", &st) == -E_NOENT);              /* onek siniri: "/mnt" != "/mntx" */
    CHECK(vfs_stat(0, "/mn", &st) == -E_NOENT);
    CHECK(vfs_stat(0, "/mnta.txt", &st) == -E_NOENT);         /* "/mnt" + "a.txt" gibi okunmamali */
    CHECK(vfs_stat(0, "/mnt/a.txt/x", &st) == -E_NOTDIR);      /* dosyanin icine girilmez */
    CHECK(vfs_stat(0, "/mnt/dev0/x", &st) == -E_NOTDIR);
    CHECK(vfs_stat(VFS_TASK_MAX, "/", &st) == -E_INVAL);

    /* kok klasor mount noktalarini listeler */
    fd = vfs_open(0, "/", O_RDONLY);
    CHECK(fd == 0);
    CHECK(vfs_readdir(0, fd, &ent) == 1 && strcmp(ent.name, "mnt") == 0 && ent.type == FS_TYPE_DIR);
    CHECK(vfs_readdir(0, fd, &ent) == 1 && strcmp(ent.name, "ro") == 0);
    CHECK(vfs_readdir(0, fd, &ent) == 1 && strcmp(ent.name, "m3") == 0);
    CHECK(vfs_readdir(0, fd, &ent) == 0);                      /* bitti */
    CHECK(vfs_readdir(0, fd, &ent) == 0);
    CHECK(vfs_close(0, fd) == 0);
}

static void test_files(void)
{
    char buf[32];
    int fd;
    int fd2;

    printf("ac / oku / yaz / konum\n");
    setup();

    /* okuma: konum ilerler, dosya sonunda 0 */
    fd = vfs_open(0, "/mnt/a.txt", O_RDONLY);
    CHECK(fd == 0);
    CHECK(vfs_read(0, fd, buf, 7) == 7 && memcmp(buf, "merhaba", 7) == 0);
    CHECK(vfs_read(0, fd, buf, 32) == 6 && memcmp(buf, " dunya", 6) == 0);
    CHECK(vfs_read(0, fd, buf, 32) == 0);
    CHECK(vfs_read(0, fd, buf, 0) == 0);
    CHECK(vfs_write(0, fd, "x", 1) == -E_BADF);                /* salt okunur acildi */

    /* lseek */
    CHECK(vfs_lseek(0, fd, 8, SEEK_SET) == 8);
    CHECK(vfs_read(0, fd, buf, 32) == 5 && memcmp(buf, "dunya", 5) == 0);
    CHECK(vfs_lseek(0, fd, -5, SEEK_END) == 8);
    CHECK(vfs_lseek(0, fd, -8, SEEK_CUR) == 0);
    CHECK(vfs_lseek(0, fd, 2, SEEK_CUR) == 2);
    CHECK(vfs_read(0, fd, buf, 3) == 3 && memcmp(buf, "rha", 3) == 0);
    CHECK(vfs_lseek(0, fd, -1, SEEK_SET) == -E_INVAL);
    CHECK(vfs_lseek(0, fd, -99, SEEK_END) == -E_INVAL);
    CHECK(vfs_lseek(0, fd, 0, 7) == -E_INVAL);
    CHECK(vfs_lseek(0, fd, 100, SEEK_SET) == 100);             /* sonun otesi: okuma 0 doner */
    CHECK(vfs_read(0, fd, buf, 4) == 0);

    /* ayni dosyaya ikinci fd: konumlar bagimsiz */
    fd2 = vfs_open(0, "/mnt/a.txt", O_RDWR);
    CHECK(fd2 == 1);
    CHECK(vfs_read(0, fd2, buf, 3) == 3 && memcmp(buf, "mer", 3) == 0);
    CHECK(vfs_write(0, fd2, "HABA", 4) == 4);                  /* konum 3'ten yazar */
    CHECK(memcmp(f_data[INO_A], "merHABA dunya", 13) == 0 && f_size[INO_A] == 13);
    CHECK(vfs_close(0, fd) == 0);
    CHECK(vfs_close(0, fd) == -E_BADF);                        /* iki kez kapatilmaz */
    CHECK(vfs_read(0, fd, buf, 1) == -E_BADF);
    CHECK(vfs_close(0, fd2) == 0);

    /* yalniz yazma kipi: okunamaz */
    fd = vfs_open(0, "/mnt/sub/b.txt", O_WRONLY);
    CHECK(fd == 0);
    CHECK(vfs_read(0, fd, buf, 1) == -E_BADF);
    CHECK(vfs_write(0, fd, "AB", 2) == 2 && memcmp(f_data[INO_B], "ABinci", 6) == 0);
    CHECK(vfs_close(0, fd) == 0);

    /* O_TRUNC: yalnizca yazma kipinde ve dosyada */
    CHECK(n_truncate == 0);
    fd = vfs_open(0, "/mnt/sub/b.txt", O_RDONLY | O_TRUNC);
    CHECK(fd == 0 && n_truncate == 0 && f_size[INO_B] == 6);
    CHECK(vfs_close(0, fd) == 0);
    fd = vfs_open(0, "/mnt/sub/b.txt", O_WRONLY | O_TRUNC);
    CHECK(fd == 0 && n_truncate == 1 && f_size[INO_B] == 0);
    CHECK(vfs_write(0, fd, "yeni", 4) == 4 && f_size[INO_B] == 4);
    CHECK(vfs_close(0, fd) == 0);

    /* O_APPEND: konum nerede olursa olsun sona yazar */
    fd = vfs_open(0, "/mnt/sub/b.txt", O_WRONLY | O_APPEND);
    CHECK(vfs_write(0, fd, "++", 2) == 2);
    CHECK(vfs_lseek(0, fd, 0, SEEK_SET) == 0);
    CHECK(vfs_write(0, fd, "!", 1) == 1);
    CHECK(f_size[INO_B] == 7 && memcmp(f_data[INO_B], "yeni++!", 7) == 0);
    CHECK(vfs_close(0, fd) == 0);

    /* aygit: konum tutulmaz, lseek olmaz */
    fd = vfs_open(0, "/mnt/dev0", O_RDWR);
    CHECK(vfs_read(0, fd, buf, 8) == 1 && buf[0] == 'X');
    CHECK(vfs_read(0, fd, buf, 8) == 1 && buf[0] == 'X');
    CHECK(vfs_write(0, fd, "abc", 3) == 3 && dev_written == 3);
    CHECK(vfs_write(0, fd, "de", 2) == 2 && dev_written == 5 && dev_last_off == 0);
    CHECK(vfs_lseek(0, fd, 0, SEEK_SET) == -E_INVAL);
    CHECK(vfs_close(0, fd) == 0);

    /* hatalar */
    CHECK(vfs_open(0, "/mnt/yok", O_RDONLY) == -E_NOENT);
    CHECK(vfs_open(0, "/mnt/yok", O_WRONLY | O_CREAT) == -E_ROFS);     /* bu FS olusturmayi desteklemiyor */
    CHECK(vfs_open(0, "/mnt/a.txt", O_RDONLY | O_CREAT) == 0 && vfs_close(0, 0) == 0);  /* var olan: sadece acar */
    CHECK(vfs_open(0, "/yok", O_WRONLY | O_CREAT) == -E_ROFS);         /* yerlesik kok de */
    CHECK(vfs_mkdir(0, "/mnt/yeni") == -E_ROFS);
    CHECK(vfs_unlink(0, "/mnt/a.txt") == -E_ROFS);
    CHECK(vfs_rename(0, "/mnt/a.txt", "/mnt/b.txt") == -E_ROFS);
    CHECK(vfs_unlink(0, "/mnt") == -E_BUSY);                           /* mount noktasi */
    CHECK(vfs_mkdir(0, "/mnt") == -E_EXIST);
    CHECK(vfs_fd_type(0, 0) == -E_BADF);
    CHECK(vfs_open(0, "/mnt/a.txt", 3) == -E_INVAL);                   /* gecersiz kip */
    CHECK(vfs_open(0, "/mnt/sub", O_WRONLY) == -E_ISDIR);
    CHECK(vfs_open(0, "/mnt/sub", O_RDWR) == -E_ISDIR);
    CHECK(vfs_open(0, "/ro/a.txt", O_WRONLY) == -E_ROFS);              /* salt okunur FS */
    CHECK(vfs_open(0, "/ro/a.txt", O_RDWR) == -E_ROFS);
    fd = vfs_open(0, "/ro/a.txt", O_RDONLY);
    CHECK(fd == 0 && vfs_read(0, fd, buf, 3) == 3);
    CHECK(vfs_close(0, fd) == 0);
    CHECK(vfs_read(0, -1, buf, 1) == -E_BADF);
    CHECK(vfs_read(0, FS_FD_MAX, buf, 1) == -E_BADF);
    CHECK(vfs_write(0, 5, buf, 1) == -E_BADF);
    CHECK(vfs_lseek(0, 5, 0, SEEK_SET) == -E_BADF);

    /* klasor fd'si: okunmaz, listelenir; dosya fd'si listelenmez */
    fd = vfs_open(0, "/mnt/sub", O_RDONLY);
    CHECK(fd == 0);
    CHECK(vfs_read(0, fd, buf, 4) == -E_ISDIR);
    CHECK(vfs_lseek(0, fd, 0, SEEK_SET) == -E_INVAL);
    {
        struct sys_dirent ent;

        CHECK(vfs_readdir(0, fd, &ent) == 1 && strcmp(ent.name, "b.txt") == 0 && ent.type == FS_TYPE_FILE);
        CHECK(vfs_readdir(0, fd, &ent) == 0);
        CHECK(vfs_close(0, fd) == 0);
        fd = vfs_open(0, "/mnt/a.txt", O_RDONLY);
        CHECK(vfs_readdir(0, fd, &ent) == -E_NOTDIR);
        CHECK(vfs_readdir(0, 6, &ent) == -E_BADF);
        CHECK(vfs_close(0, fd) == 0);
    }
}

static void test_fd_table(void)
{
    char buf[8];
    int fd;

    printf("fd tablosu ve gorevler\n");
    setup();

    /* en kucuk bos numara verilir; FS_FD_MAX'ta dolar */
    for (int i = 0; i < FS_FD_MAX; i++) {
        CHECK(vfs_open(0, "/mnt/a.txt", O_RDONLY) == i);
    }
    CHECK(vfs_open(0, "/mnt/a.txt", O_RDONLY) == -E_MFILE);
    CHECK(vfs_close(0, 3) == 0);
    CHECK(vfs_open(0, "/mnt/sub/b.txt", O_RDONLY) == 3);       /* bosalan yuva yeniden kullanilir */
    CHECK(vfs_read(0, 3, buf, 6) == 6 && memcmp(buf, "ikinci", 6) == 0);
    CHECK(vfs_open(0, "/mnt/a.txt", O_RDWR | O_TRUNC) == -E_MFILE);
    CHECK(n_truncate == 0);                                    /* yer yokken dosya silinmemeli */

    /* gorevler birbirinin fd'lerini gormez */
    CHECK(vfs_read(1, 0, buf, 1) == -E_BADF);
    fd = vfs_open(1, "/mnt/a.txt", O_RDONLY);
    CHECK(fd == 0);
    CHECK(vfs_lseek(1, fd, 8, SEEK_SET) == 8);
    CHECK(vfs_read(0, 0, buf, 3) == 3 && memcmp(buf, "mer", 3) == 0);  /* gorev 0'in konumu etkilenmedi */
    CHECK(vfs_close(1, fd) == 0);
    CHECK(vfs_read(0, 0, buf, 1) == 1);                        /* gorev 0'in fd'si hala acik */

    /* reset: hepsi kapanir; console_path verilirse fd 0-2 ona acilir */
    vfs_task_reset(0, 0);
    CHECK(vfs_read(0, 0, buf, 1) == -E_BADF);
    vfs_task_reset(0, "/mnt/dev0");
    CHECK(vfs_read(0, 0, buf, 1) == 1 && buf[0] == 'X');
    CHECK(vfs_write(0, 1, "a", 1) == 1);
    CHECK(vfs_write(0, 2, "a", 1) == 1);
    CHECK(vfs_read(0, 3, buf, 1) == -E_BADF);
    CHECK(vfs_open(0, "/mnt/a.txt", O_RDONLY) == 3);
    CHECK(vfs_open(VFS_TASK_MAX, "/mnt/a.txt", O_RDONLY) == -E_INVAL);
}

static void test_cwd(void)
{
    char buf[FS_PATH_MAX];
    struct sys_stat st;
    int fd;

    printf("calisma dizini\n");
    setup();
    CHECK(vfs_getcwd(0, buf, sizeof buf) == 1 && strcmp(buf, "/") == 0);
    CHECK(vfs_chdir(0, "/mnt/sub") == 0);
    CHECK(vfs_getcwd(0, buf, sizeof buf) == 8 && strcmp(buf, "/mnt/sub") == 0);
    CHECK(vfs_stat(0, "b.txt", &st) == 0 && st.size == 6);     /* goreli yol */
    CHECK(vfs_stat(0, "../a.txt", &st) == 0 && st.size == 13);
    CHECK(vfs_stat(0, "a.txt", &st) == -E_NOENT);
    fd = vfs_open(0, "./b.txt", O_RDONLY);
    CHECK(fd == 0 && vfs_read(0, fd, buf, 6) == 6 && memcmp(buf, "ikinci", 6) == 0);
    CHECK(vfs_close(0, fd) == 0);

    CHECK(vfs_chdir(0, "..") == 0);
    CHECK(vfs_getcwd(0, buf, sizeof buf) == 4 && strcmp(buf, "/mnt") == 0);
    CHECK(vfs_chdir(0, "sub/") == 0);                          /* sondaki "/" saklanmaz */
    CHECK(vfs_getcwd(0, buf, sizeof buf) == 8 && strcmp(buf, "/mnt/sub") == 0);
    CHECK(vfs_chdir(0, "../../..") == 0);
    CHECK(vfs_getcwd(0, buf, sizeof buf) == 1 && strcmp(buf, "/") == 0);

    /* basarisiz chdir cwd'yi degistirmez */
    CHECK(vfs_chdir(0, "/mnt") == 0);
    CHECK(vfs_chdir(0, "yok") == -E_NOENT);
    CHECK(vfs_chdir(0, "a.txt") == -E_NOTDIR);
    CHECK(vfs_chdir(0, "dev0") == -E_NOTDIR);
    CHECK(vfs_getcwd(0, buf, sizeof buf) == 4 && strcmp(buf, "/mnt") == 0);

    /* kucuk tampon */
    CHECK(vfs_getcwd(0, buf, 4) == -E_INVAL);
    CHECK(vfs_getcwd(0, buf, 5) == 4);

    /* gorev basina ayri */
    CHECK(vfs_getcwd(1, buf, sizeof buf) == 1 && strcmp(buf, "/") == 0);
    vfs_task_reset(0, 0);
    CHECK(vfs_getcwd(0, buf, sizeof buf) == 1 && strcmp(buf, "/") == 0);
}

int main(void)
{
    test_normalize();
    test_mount_resolve();
    test_files();
    test_fd_table();
    test_cwd();
    printf("%d kontrol, %d hata\n%s: test_vfs\n", checks, failures, failures == 0 ? "PASS" : "FAIL");
    return failures == 0 ? 0 : 1;
}
