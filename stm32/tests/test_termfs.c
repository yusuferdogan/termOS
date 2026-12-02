/*
 * test_termfs.c — TermFS'in (fs/termfs.c) PC'de calisan birim testleri
 *
 * TermFS, VFS'in koku olarak mount edilir ve cogu test uygulamanin gorecegi
 * yoldan (vfs_open, vfs_write, ...) yapilir; boylece VFS'in olusturma / silme /
 * tasima kodu da sinanir. Her adimdan sonra termfs_check() (fsck) calisir.
 *
 * Son test rastgele islemler yapar ve sonucu bellekteki basit bir modelle
 * karsilastirir: dosya sistemi ne derse desin, model "olmasi gereken"i bilir.
 *
 * Calistirma: stm32 klasorunde "make test".
 */
#include <stdio.h>
#include <string.h>
#include "termfs.h"

static int checks;
static int failures;

#define CHECK(cond) \
    do { checks++; if (!(cond)) { failures++; \
         printf("  FAIL %s:%d  %s\n", __FILE__, __LINE__, #cond); } } while (0)
#define FSCK() \
    do { int line_ = termfs_check(); checks++; if (line_ != 0) { failures++; \
         printf("  FAIL %s:%d  fsck: termfs.c satir %d\n", __FILE__, __LINE__, line_); } } while (0)

static _Alignas(8) uint8_t image[TFS_IMAGE_SIZE];
static _Alignas(8) uint8_t image2[TFS_IMAGE_SIZE];

#define T 0     /* testlerde kullanilan gorev numarasi */

static uint32_t rng_state = 0x1234567u;

static uint32_t rnd(void)
{
    rng_state ^= rng_state << 13;
    rng_state ^= rng_state >> 17;
    rng_state ^= rng_state << 5;
    return rng_state;
}

static void setup(void)
{
    vfs_init();
    termfs_format(image);
    CHECK(termfs_mount(image) == 0);
    CHECK(vfs_mount_root(&termfs_ops, TFS_ROOT_INO) == 0);
}

static uint32_t free_blocks(void)
{
    termfs_stats_t st;

    termfs_stats(&st);
    return st.blocks_free;
}

static uint32_t free_inodes(void)
{
    termfs_stats_t st;

    termfs_stats(&st);
    return st.inodes_free;
}

/* Dosyayi (yoksa olusturup) bastan yazar. */
static int put(const char *path, const void *data, uint32_t n)
{
    int fd = vfs_open(T, path, O_WRONLY | O_CREAT | O_TRUNC);
    int r;

    if (fd < 0) {
        return fd;
    }
    r = vfs_write(T, fd, data, n);
    (void)vfs_close(T, fd);
    return r;
}

static int file_size(const char *path)
{
    struct sys_stat st;
    int r = vfs_stat(T, path, &st);

    return r < 0 ? r : (int)st.size;
}

/* Dosyanin tamami beklenen icerikle ayni mi? */
static int same(const char *path, const void *want, uint32_t n)
{
    static uint8_t got[TFS_MAX_FILE + 16];
    int fd = vfs_open(T, path, O_RDONLY);
    uint32_t total = 0;
    int r;

    if (fd < 0) {
        return 0;
    }
    while ((r = vfs_read(T, fd, got + total, 1u + rnd() % 700u)) > 0) {
        total += (uint32_t)r;
        if (total > TFS_MAX_FILE) {
            break;
        }
    }
    (void)vfs_close(T, fd);
    return r == 0 && total == n && memcmp(got, want, n) == 0;
}

/* ---------------------------------------------------------------- testler */

static void test_format_mount(void)
{
    termfs_stats_t st;
    struct sys_stat s;
    struct sys_dirent ent;
    int fd;

    printf("formatlama ve mount\n");
    memset(image, 0xA5, sizeof image);
    CHECK(termfs_mount(image) == -E_INVAL);             /* cop: super blok yok */
    setup();
    FSCK();
    termfs_stats(&st);
    CHECK(st.blocks_total == 90 && st.blocks_free == 89);       /* kok klasor 1 blok */
    CHECK(st.inodes_total == 64 && st.inodes_free == 63);
    CHECK(memcmp(image, "TMFS", 4) == 0);
    CHECK(vfs_stat(T, "/", &s) == 0 && s.type == FS_TYPE_DIR);
    fd = vfs_open(T, "/", O_RDONLY);
    CHECK(fd == 0 && vfs_readdir(T, fd, &ent) == 0);    /* bos: "." ve ".." listelenmez */
    CHECK(vfs_close(T, fd) == 0);

    /* gecersiz goruntuler mount edilmez */
    CHECK(termfs_mount(0) == -E_INVAL);
    CHECK(termfs_mount(image + 1) == -E_INVAL);         /* hizasiz */
    memcpy(image2, image, sizeof image);
    image2[0] = 'X';
    CHECK(termfs_mount(image2) == -E_INVAL);            /* magic */
    memcpy(image2, image, sizeof image);
    image2[4] = 2;
    CHECK(termfs_mount(image2) == -E_INVAL);            /* surum */
    memcpy(image2, image, sizeof image);
    image2[8] = 97;
    CHECK(termfs_mount(image2) == -E_INVAL);            /* blok sayisi */
    memcpy(image2, image, sizeof image);
    image2[TFS_INODE_BLOCK * TFS_BLOCK_SIZE] = 0;
    CHECK(termfs_mount(image2) == -E_INVAL);            /* kok inode klasor degil */
    FSCK();                                             /* basarisiz mount eskisini bozmadi */

    /* goruntu yalnizca bayttir: kopyasi da ayni dosya sistemidir (snapshot'in temeli) */
    CHECK(put("/a.txt", "merhaba", 7) == 7);
    memcpy(image2, image, sizeof image);
    CHECK(termfs_mount(image2) == 0);
    CHECK(same("/a.txt", "merhaba", 7));
    FSCK();
    CHECK(termfs_mount(image) == 0);
}

static void test_files(void)
{
    static uint8_t pat[TFS_MAX_FILE];
    static uint8_t buf[TFS_MAX_FILE];
    uint32_t base;
    uint32_t gen;
    int fd;

    printf("dosyalar: olustur / yaz / oku\n");
    setup();
    base = free_blocks();
    for (uint32_t i = 0; i < sizeof pat; i++) {
        pat[i] = (uint8_t)(i * 7u + (i >> 8));
    }

    /* olusturma */
    CHECK(vfs_open(T, "/yok.txt", O_RDONLY) == -E_NOENT);
    CHECK(vfs_open(T, "/yok.txt", O_WRONLY) == -E_NOENT);               /* O_CREAT yoksa olusturmaz */
    CHECK(vfs_open(T, "/yok/x.txt", O_WRONLY | O_CREAT) == -E_NOENT);   /* aradaki klasor yok */
    gen = termfs_generation();
    fd = vfs_open(T, "/a.txt", O_WRONLY | O_CREAT);
    CHECK(fd == 0 && file_size("/a.txt") == 0);
    CHECK(termfs_generation() != gen);                                  /* goruntu degisti */
    CHECK(free_blocks() == base);                                       /* bos dosya blok tutmaz */
    CHECK(free_inodes() == 62);

    /* blok sinirlarini asan yazma, parca parca */
    CHECK(vfs_write(T, fd, pat, 100) == 100);
    CHECK(vfs_write(T, fd, pat + 100, 412) == 412);                     /* tam 512: blok doldu */
    CHECK(free_blocks() == base - 1);
    CHECK(vfs_write(T, fd, pat + 512, 1) == 1);                         /* 513: ikinci blok */
    CHECK(free_blocks() == base - 2);
    CHECK(vfs_write(T, fd, pat + 513, 787) == 787);                     /* 1300 */
    CHECK(vfs_close(T, fd) == 0);
    CHECK(file_size("/a.txt") == 1300 && free_blocks() == base - 3);
    CHECK(same("/a.txt", pat, 1300));
    FSCK();

    /* O_CREAT var olan dosyayi bozmaz; ortasina yazma boyu degistirmez */
    fd = vfs_open(T, "/a.txt", O_RDWR | O_CREAT);
    CHECK(fd == 0 && file_size("/a.txt") == 1300);
    CHECK(vfs_lseek(T, fd, 510, SEEK_SET) == 510);
    CHECK(vfs_write(T, fd, "ABCD", 4) == 4);                            /* iki bloga yayilir */
    memcpy(pat + 510, "ABCD", 4);
    CHECK(vfs_lseek(T, fd, 508, SEEK_SET) == 508);
    CHECK(vfs_read(T, fd, buf, 8) == 8 && memcmp(buf, pat + 508, 8) == 0);
    CHECK(vfs_lseek(T, fd, 1290, SEEK_SET) == 1290);
    CHECK(vfs_read(T, fd, buf, 100) == 10);                             /* sona kadar */
    CHECK(vfs_read(T, fd, buf, 100) == 0);
    CHECK(vfs_close(T, fd) == 0);
    CHECK(same("/a.txt", pat, 1300) && free_blocks() == base - 3);

    /* O_APPEND */
    fd = vfs_open(T, "/a.txt", O_WRONLY | O_APPEND);
    CHECK(vfs_write(T, fd, pat + 1300, 50) == 50);
    CHECK(vfs_close(T, fd) == 0);
    CHECK(same("/a.txt", pat, 1350));

    /* O_TRUNC bloklari geri verir */
    fd = vfs_open(T, "/a.txt", O_WRONLY | O_TRUNC);
    CHECK(fd == 0 && file_size("/a.txt") == 0 && free_blocks() == base);
    CHECK(vfs_close(T, fd) == 0);
    FSCK();

    /* sonun otesine yazma: aradaki bosluk sifir okunur */
    fd = vfs_open(T, "/a.txt", O_RDWR);
    CHECK(vfs_lseek(T, fd, 2000, SEEK_SET) == 2000);
    CHECK(vfs_write(T, fd, "son", 3) == 3);
    CHECK(file_size("/a.txt") == 2003 && free_blocks() == base - 4);
    memset(buf, 0, 2000);
    memcpy(buf + 2000, "son", 3);
    CHECK(same("/a.txt", buf, 2003));
    CHECK(vfs_close(T, fd) == 0);
    FSCK();
    /* kisaltip yeniden uzatinca eski veri geri gelmemeli */
    CHECK(put("/a.txt", pat, 1500) == 1500);
    fd = vfs_open(T, "/a.txt", O_WRONLY | O_TRUNC);
    CHECK(vfs_lseek(T, fd, 1000, SEEK_SET) == 1000);
    CHECK(vfs_write(T, fd, "x", 1) == 1);
    CHECK(vfs_close(T, fd) == 0);
    memset(buf, 0, 1000);
    buf[1000] = 'x';
    CHECK(same("/a.txt", buf, 1001));
    FSCK();

    /* en buyuk dosya: 12 blok = 6144 bayt */
    CHECK(put("/b.bin", pat, TFS_MAX_FILE) == (int)TFS_MAX_FILE);
    CHECK(file_size("/b.bin") == (int)TFS_MAX_FILE && same("/b.bin", pat, TFS_MAX_FILE));
    fd = vfs_open(T, "/b.bin", O_WRONLY | O_APPEND);
    CHECK(vfs_write(T, fd, "x", 1) == -E_FBIG);                         /* bir bayt bile sigmaz */
    CHECK(vfs_close(T, fd) == 0);
    fd = vfs_open(T, "/b.bin", O_RDWR);
    CHECK(vfs_lseek(T, fd, (int32_t)TFS_MAX_FILE - 10, SEEK_SET) == (int)TFS_MAX_FILE - 10);
    CHECK(vfs_write(T, fd, pat, 50) == 10);                             /* sigan kadari */
    CHECK(vfs_lseek(T, fd, (int32_t)TFS_MAX_FILE + 100, SEEK_SET) == (int)TFS_MAX_FILE + 100);
    CHECK(vfs_write(T, fd, pat, 5) == -E_FBIG);
    CHECK(vfs_read(T, fd, buf, 5) == 0);
    CHECK(vfs_close(T, fd) == 0);
    CHECK(file_size("/b.bin") == (int)TFS_MAX_FILE);
    FSCK();

    /* klasor dosya gibi yazilip okunamaz */
    CHECK(vfs_mkdir(T, "/d") == 0);
    CHECK(vfs_open(T, "/d", O_WRONLY) == -E_ISDIR);
    CHECK(vfs_open(T, "/d", O_WRONLY | O_CREAT | O_TRUNC) == -E_ISDIR);
    CHECK(vfs_open(T, "/a.txt/x", O_WRONLY | O_CREAT) == -E_NOTDIR);    /* dosyanin altinda dosya olmaz */

    /* silme: bloklar ve inode geri gelir; acik dosya silinmez */
    fd = vfs_open(T, "/b.bin", O_RDONLY);
    CHECK(vfs_unlink(T, "/b.bin") == -E_BUSY);
    CHECK(vfs_close(T, fd) == 0);
    CHECK(vfs_unlink(T, "/b.bin") == 0);
    CHECK(vfs_unlink(T, "/b.bin") == -E_NOENT);
    CHECK(vfs_unlink(T, "/a.txt") == 0);
    CHECK(vfs_unlink(T, "/d") == 0);
    CHECK(free_blocks() == base && free_inodes() == 63);
    FSCK();

    /* olusturup silmek goruntuyu bayt bayt eski haline getirir */
    memcpy(image2, image, sizeof image);
    CHECK(vfs_mkdir(T, "/gecici") == 0 && put("/gecici/x", pat, 3000) == 3000);
    CHECK(vfs_rename(T, "/gecici/x", "/y") == 0 && put("/y", pat, 100) == 100);
    CHECK(memcmp(image2, image, sizeof image) != 0);
    CHECK(vfs_unlink(T, "/y") == 0 && vfs_unlink(T, "/gecici") == 0);
    CHECK(memcmp(image2, image, sizeof image) == 0);

    /* fd tablosu doluyken O_CREAT dosya birakmaz */
    for (int i = 0; i < FS_FD_MAX; i++) {
        CHECK(vfs_open(T, "/", O_RDONLY) == i);
    }
    CHECK(vfs_open(T, "/yeni", O_WRONLY | O_CREAT) == -E_MFILE);
    CHECK(file_size("/yeni") == -E_NOENT);
    vfs_task_reset(T, 0);
}

static void test_dirs(void)
{
    struct sys_dirent ent;
    struct sys_stat st;
    char name[40];
    uint32_t base;
    int fd;
    int n;

    printf("klasorler\n");
    setup();
    base = free_blocks();

    CHECK(vfs_mkdir(T, "/home") == 0);
    CHECK(vfs_mkdir(T, "/home") == -E_EXIST);
    CHECK(vfs_mkdir(T, "/") == -E_EXIST);
    CHECK(vfs_mkdir(T, "/yok/alt") == -E_NOENT);
    CHECK(vfs_mkdir(T, "/home/ali") == 0);
    CHECK(vfs_mkdir(T, "/home/ali/belgeler") == 0);
    CHECK(put("/home/ali/not.txt", "bir", 3) == 3);
    CHECK(vfs_mkdir(T, "/home/ali/not.txt") == -E_EXIST);               /* ayni adda dosya var */
    CHECK(vfs_open(T, "/home/ali/belgeler", O_WRONLY | O_CREAT) == -E_ISDIR);
    CHECK(vfs_mkdir(T, "/home/ali/not.txt/x") == -E_NOTDIR);
    CHECK(vfs_stat(T, "/home/ali/belgeler", &st) == 0 && st.type == FS_TYPE_DIR && st.size == 0);
    CHECK(free_blocks() == base - 4);                                   /* 3 klasor + 1 dosya blogu */
    FSCK();

    /* goreli yollar ve ".." TermFS uzerinde */
    CHECK(vfs_chdir(T, "/home/ali") == 0);
    CHECK(file_size("not.txt") == 3);
    CHECK(file_size("../ali/./not.txt") == 3);
    CHECK(put("belgeler/b.txt", "iki", 3) == 3);
    CHECK(file_size("/home/ali/belgeler/b.txt") == 3);
    CHECK(vfs_mkdir(T, "../veli") == 0);
    CHECK(vfs_stat(T, "/home/veli", &st) == 0 && st.type == FS_TYPE_DIR);
    CHECK(vfs_chdir(T, "/") == 0);

    /* listeleme: olusturma sirasiyla, "." ve ".." yok */
    fd = vfs_open(T, "/home/ali", O_RDONLY);
    CHECK(vfs_readdir(T, fd, &ent) == 1 && strcmp(ent.name, "belgeler") == 0 && ent.type == FS_TYPE_DIR);
    CHECK(vfs_readdir(T, fd, &ent) == 1 && strcmp(ent.name, "not.txt") == 0 && ent.type == FS_TYPE_FILE);
    CHECK(vfs_readdir(T, fd, &ent) == 0);
    CHECK(vfs_read(T, fd, name, 4) == -E_ISDIR);
    CHECK(vfs_close(T, fd) == 0);

    /* silme kurallari */
    CHECK(vfs_unlink(T, "/home/ali") == -E_NOTEMPTY);
    CHECK(vfs_unlink(T, "/home/ali/belgeler") == -E_NOTEMPTY);
    CHECK(vfs_unlink(T, "/") == -E_BUSY);
    CHECK(vfs_unlink(T, "/home/ali/belgeler/b.txt") == 0);
    CHECK(vfs_unlink(T, "/home/ali/belgeler") == 0);                    /* bos klasor silinir */
    CHECK(vfs_stat(T, "/home/ali/belgeler", &st) == -E_NOENT);
    FSCK();

    /* silinen girdinin yeri yeniden kullanilir: listede ayni siraya gelir */
    CHECK(vfs_mkdir(T, "/home/ali/yeni") == 0);
    fd = vfs_open(T, "/home/ali", O_RDONLY);
    CHECK(vfs_readdir(T, fd, &ent) == 1 && strcmp(ent.name, "yeni") == 0);
    CHECK(vfs_readdir(T, fd, &ent) == 1 && strcmp(ent.name, "not.txt") == 0);
    CHECK(vfs_close(T, fd) == 0);

    /* ad siniri: 27 karakter olur, 28 olmaz */
    memset(name, 'u', sizeof name);
    name[0] = '/';
    name[1 + FS_NAME_MAX] = '\0';
    CHECK(put(name, "x", 1) == 1 && file_size(name) == 1);
    fd = vfs_open(T, "/", O_RDONLY);
    n = 0;
    while (vfs_readdir(T, fd, &ent) == 1) {
        n += (strlen(ent.name) == FS_NAME_MAX);
    }
    CHECK(n == 1);
    CHECK(vfs_close(T, fd) == 0);
    CHECK(vfs_unlink(T, name) == 0);
    name[1 + FS_NAME_MAX] = 'u';
    name[2 + FS_NAME_MAX] = '\0';
    CHECK(put(name, "x", 1) == -E_NAMETOOLONG);
    CHECK(vfs_mkdir(T, name) == -E_NAMETOOLONG);
    FSCK();

    /* buyuyen klasor: 16 girdi bir blok; 40 dosya 3 blok ister, silinince geri verir */
    CHECK(vfs_mkdir(T, "/cok") == 0);
    base = free_blocks();
    for (int i = 0; i < 40; i++) {
        snprintf(name, sizeof name, "/cok/dosya%02d", i);
        CHECK(vfs_open(T, name, O_WRONLY | O_CREAT) == 0 && vfs_close(T, 0) == 0);
    }
    CHECK(free_blocks() == base - 2);                                   /* (2 + 40) * 32 = 1344 bayt */
    FSCK();
    fd = vfs_open(T, "/cok", O_RDONLY);
    for (n = 0; vfs_readdir(T, fd, &ent) == 1; n++) {
        snprintf(name, sizeof name, "dosya%02d", n);
        CHECK(strcmp(ent.name, name) == 0);
    }
    CHECK(n == 40);
    CHECK(vfs_close(T, fd) == 0);
    for (int i = 39; i >= 20; i--) {                                    /* sondan sil: klasor kisalir */
        snprintf(name, sizeof name, "/cok/dosya%02d", i);
        CHECK(vfs_unlink(T, name) == 0);
    }
    CHECK(free_blocks() == base - 1);                                   /* (2 + 20) * 32 = 704 bayt */
    for (int i = 0; i < 19; i++) {                                      /* bastan sil: sondaki girdi durur */
        snprintf(name, sizeof name, "/cok/dosya%02d", i);
        CHECK(vfs_unlink(T, name) == 0);
    }
    CHECK(free_blocks() == base - 1);
    FSCK();
    CHECK(vfs_unlink(T, "/cok") == -E_NOTEMPTY);
    CHECK(vfs_unlink(T, "/cok/dosya19") == 0);
    CHECK(free_blocks() == base);                                       /* yalnizca "." ve ".." kaldi */
    CHECK(vfs_unlink(T, "/cok") == 0);
    FSCK();
}

static void test_rename(void)
{
    struct sys_stat st;
    uint32_t blocks;
    uint32_t inodes;
    int fd;

    printf("yeniden adlandirma / tasima\n");
    setup();
    CHECK(vfs_mkdir(T, "/a") == 0 && vfs_mkdir(T, "/b") == 0 && vfs_mkdir(T, "/a/alt") == 0);
    CHECK(put("/a/x.txt", "icerik", 6) == 6);
    CHECK(put("/a/alt/derin.txt", "derin", 5) == 5);
    blocks = free_blocks();
    inodes = free_inodes();

    CHECK(vfs_rename(T, "/a/x.txt", "/a/y.txt") == 0);                  /* ayni klasorde */
    CHECK(file_size("/a/x.txt") == -E_NOENT && same("/a/y.txt", "icerik", 6));
    CHECK(vfs_rename(T, "/a/y.txt", "/b/z.txt") == 0);                  /* baska klasore */
    CHECK(file_size("/a/y.txt") == -E_NOENT && same("/b/z.txt", "icerik", 6));
    CHECK(vfs_rename(T, "/b/z.txt", "/b/z.txt") == 0);                  /* kendisine: degisiklik yok */
    CHECK(same("/b/z.txt", "icerik", 6));
    FSCK();

    CHECK(vfs_rename(T, "/yok", "/b/q") == -E_NOENT);
    CHECK(vfs_rename(T, "/b/z.txt", "/yok/q") == -E_NOENT);
    CHECK(put("/b/dolu.txt", "dolu", 4) == 4);
    CHECK(vfs_rename(T, "/b/z.txt", "/b/dolu.txt") == -E_EXIST);        /* uzerine yazmaz */
    CHECK(vfs_rename(T, "/b/z.txt", "/a") == -E_EXIST);
    CHECK(same("/b/z.txt", "icerik", 6) && same("/b/dolu.txt", "dolu", 4));
    CHECK(vfs_unlink(T, "/b/dolu.txt") == 0);
    CHECK(vfs_rename(T, "/b/z.txt", "/b/z.txt/alt") == -E_NOTDIR);
    CHECK(vfs_rename(T, "/", "/kok") == -E_BUSY);
    CHECK(vfs_rename(T, "/a", "/") == -E_BUSY);

    /* klasor tasima: icindekiler birlikte gider, ".." yeni yeri gosterir (fsck denetler) */
    CHECK(vfs_rename(T, "/a/alt", "/b/tasindi") == 0);
    CHECK(same("/b/tasindi/derin.txt", "derin", 5));
    CHECK(vfs_stat(T, "/a/alt", &st) == -E_NOENT);
    CHECK(vfs_chdir(T, "/b/tasindi") == 0 && file_size("../z.txt") == 6);
    CHECK(vfs_chdir(T, "/") == 0);
    FSCK();
    CHECK(vfs_rename(T, "/b", "/b/tasindi/ic") == -E_INVAL);            /* kendi icine tasinamaz */
    CHECK(vfs_rename(T, "/b", "/b/ic") == -E_INVAL);
    CHECK(vfs_rename(T, "/b", "/bb") == 0);                             /* "/b" on eki ama alt klasoru degil */
    CHECK(same("/bb/tasindi/derin.txt", "derin", 5));
    FSCK();

    /* acik dosya tasinabilir: fd ayni dosyayi gostermeye devam eder */
    fd = vfs_open(T, "/bb/z.txt", O_RDWR);
    CHECK(vfs_rename(T, "/bb/z.txt", "/a/acik.txt") == 0);
    CHECK(vfs_write(T, fd, "ICERIK", 6) == 6);
    CHECK(vfs_close(T, fd) == 0);
    CHECK(same("/a/acik.txt", "ICERIK", 6));

    CHECK(free_blocks() == blocks && free_inodes() == inodes);          /* tasimak yer harcamaz */
    FSCK();
}

/* Minimal ikinci dosya sistemi: mount noktasi ve salt okunur davranis icin. */
static int ro_lookup(uint32_t dir, const char *name, uint32_t *ino)
{
    (void)dir;
    if (strcmp(name, "f") == 0) {
        *ino = 1;
        return 0;
    }
    return -E_NOENT;
}

static int ro_stat(uint32_t ino, struct sys_stat *st)
{
    st->type = ino == 0 ? FS_TYPE_DIR : FS_TYPE_FILE;
    st->size = 0;
    return 0;
}

static const vfs_ops_t ro_ops = { .lookup = ro_lookup, .stat = ro_stat };

static void test_mounts(void)
{
    struct sys_dirent ent;
    struct sys_stat st;
    int fd;

    printf("mount noktalari ve salt okunur dosya sistemi\n");
    setup();
    CHECK(termfs_make_defaults() == 0);
    FSCK();
    CHECK(vfs_mount("/dev", &ro_ops, 0) == 0);

    /* ilk acilis icerigi */
    CHECK(vfs_stat(T, "/etc/rc", &st) == 0 && st.type == FS_TYPE_FILE && st.size > 10);
    CHECK(vfs_stat(T, "/etc/motd", &st) == 0 && st.size > 10);
    CHECK(vfs_stat(T, "/home/readme.txt", &st) == 0 && st.size > 10);
    CHECK(vfs_stat(T, "/proc", &st) == 0 && st.type == FS_TYPE_DIR);
    fd = vfs_open(T, "/", O_RDONLY);
    CHECK(vfs_readdir(T, fd, &ent) == 1 && strcmp(ent.name, "dev") == 0);
    CHECK(vfs_readdir(T, fd, &ent) == 1 && strcmp(ent.name, "proc") == 0);
    CHECK(vfs_readdir(T, fd, &ent) == 1 && strcmp(ent.name, "etc") == 0);
    CHECK(vfs_readdir(T, fd, &ent) == 1 && strcmp(ent.name, "home") == 0);
    CHECK(vfs_readdir(T, fd, &ent) == 0);
    CHECK(vfs_close(T, fd) == 0);

    /* /dev artik oteki dosya sistemi: TermFS'teki bos klasor gorunmez */
    CHECK(vfs_stat(T, "/dev/f", &st) == 0 && st.type == FS_TYPE_FILE);
    CHECK(vfs_open(T, "/dev/yeni", O_WRONLY | O_CREAT) == -E_ROFS);
    CHECK(vfs_mkdir(T, "/dev/alt") == -E_ROFS);
    CHECK(vfs_unlink(T, "/dev/f") == -E_ROFS);
    CHECK(vfs_rename(T, "/dev/f", "/dev/g") == -E_ROFS);
    CHECK(vfs_rename(T, "/dev/f", "/home/f") == -E_XDEV);               /* dosya sistemleri arasi */
    CHECK(vfs_rename(T, "/home/readme.txt", "/dev/r") == -E_XDEV);

    /* mount noktasi silinemez, tasinamaz, yeniden olusturulamaz */
    CHECK(vfs_unlink(T, "/dev") == -E_BUSY);
    CHECK(vfs_rename(T, "/dev", "/aygit") == -E_BUSY);
    CHECK(vfs_rename(T, "/home", "/dev") == -E_BUSY);
    CHECK(vfs_mkdir(T, "/dev") == -E_EXIST);
    CHECK(vfs_open(T, "/dev", O_WRONLY | O_CREAT) == -E_ISDIR);
    CHECK(vfs_unlink(T, "/proc") == 0);                                 /* mount edilmemis: siradan bos klasor */
    FSCK();
}

static void test_full(void)
{
    static uint8_t big[TFS_MAX_FILE];
    char name[32];
    uint32_t inodes;
    int n = 0;
    int r;
    int fd;

    printf("dolu disk\n");
    setup();
    memset(big, 0x5A, sizeof big);

    /* 89 bos blok: 7 tam dosya (84 blok) + 5 blokluk parca */
    for (;;) {
        snprintf(name, sizeof name, "/f%d", n);
        r = put(name, big, sizeof big);
        if (r != (int)sizeof big) {
            break;
        }
        n++;
    }
    CHECK(n == 7);
    CHECK(r == 5 * (int)TFS_BLOCK_SIZE);                                /* sigan kadari yazildi */
    CHECK(file_size("/f7") == 5 * (int)TFS_BLOCK_SIZE && free_blocks() == 0);
    FSCK();

    /* yer yokken: yazma, klasor, bosluklu yazma; hicbiri iz birakmamali */
    inodes = free_inodes();
    CHECK(put("/yeni", "x", 1) == -E_NOSPC);                            /* dosya olusur ama bos kalir */
    CHECK(file_size("/yeni") == 0 && free_inodes() == inodes - 1);
    CHECK(vfs_mkdir(T, "/klasor") == -E_NOSPC);                         /* klasor blok ister */
    CHECK(file_size("/klasor") == -E_NOENT && free_inodes() == inodes - 1);
    fd = vfs_open(T, "/f7", O_WRONLY | O_APPEND);
    CHECK(vfs_write(T, fd, "x", 1) == -E_NOSPC);
    CHECK(vfs_close(T, fd) == 0);
    CHECK(file_size("/f7") == 5 * (int)TFS_BLOCK_SIZE);
    fd = vfs_open(T, "/f0", O_WRONLY);                                  /* var olan bloklarin uzerine yazmak serbest */
    CHECK(vfs_write(T, fd, "abc", 3) == 3);
    CHECK(vfs_close(T, fd) == 0);
    FSCK();

    /* bir blok bosalt: bosluklu yazma 3 blok ister, 1 var -> hicbir sey ayrilmamali */
    fd = vfs_open(T, "/f7", O_WRONLY | O_TRUNC);
    CHECK(vfs_write(T, fd, big, 4 * TFS_BLOCK_SIZE) == 4 * (int)TFS_BLOCK_SIZE);
    CHECK(vfs_close(T, fd) == 0);
    CHECK(free_blocks() == 1);
    fd = vfs_open(T, "/yeni", O_WRONLY);
    CHECK(vfs_lseek(T, fd, 2 * (int32_t)TFS_BLOCK_SIZE + 10, SEEK_SET) > 0);
    CHECK(vfs_write(T, fd, "x", 1) == -E_NOSPC);
    CHECK(file_size("/yeni") == 0 && free_blocks() == 1);               /* yarim ayrilan bloklar geri verildi */
    CHECK(vfs_lseek(T, fd, 0, SEEK_SET) == 0);
    CHECK(vfs_write(T, fd, big, 1000) == (int)TFS_BLOCK_SIZE);          /* 1 blok sigdi */
    CHECK(vfs_close(T, fd) == 0);
    CHECK(free_blocks() == 0);
    FSCK();

    /* silince yer geri gelir */
    CHECK(vfs_unlink(T, "/f3") == 0);
    CHECK(free_blocks() == TFS_DIRECT);
    CHECK(vfs_mkdir(T, "/klasor") == 0);
    FSCK();

    /* inode tukenmesi: 63 bos inode'un hepsi kullanilir, 64. dosya olusmaz */
    setup();
    for (n = 0; n < 70; n++) {
        snprintf(name, sizeof name, "/i%d", n);
        fd = vfs_open(T, name, O_WRONLY | O_CREAT);
        if (fd < 0) {
            break;
        }
        CHECK(vfs_close(T, fd) == 0);
    }
    CHECK(n == 63 && fd == -E_NOSPC && free_inodes() == 0);
    CHECK(vfs_mkdir(T, "/k") == -E_NOSPC);
    FSCK();
    CHECK(vfs_unlink(T, "/i10") == 0);
    CHECK(vfs_mkdir(T, "/k") == 0);                                     /* bosalan inode yeniden kullanilir */
    CHECK(free_inodes() == 0);
    FSCK();

    /* klasor buyuyemezse dosya olusmaz ve inode sizmaz */
    setup();
    CHECK(vfs_mkdir(T, "/d") == 0);
    for (n = 0; n < 14; n++) {                                          /* /d'nin ilk blogu doldu (2 + 14) */
        snprintf(name, sizeof name, "/d/e%d", n);
        CHECK(vfs_open(T, name, O_WRONLY | O_CREAT) == 0 && vfs_close(T, 0) == 0);
    }
    for (n = 0; put("/dolgu", big, sizeof big) > 0 && n < 20; n++) {
        snprintf(name, sizeof name, "/dolgu%d", n);
        CHECK(vfs_rename(T, "/dolgu", name) == 0);
    }
    CHECK(free_blocks() == 0);
    inodes = free_inodes();
    CHECK(vfs_open(T, "/d/tasan", O_WRONLY | O_CREAT) == -E_NOSPC);
    CHECK(vfs_rename(T, "/dolgu0", "/d/tasan") == -E_NOSPC);            /* tasima da klasoru buyutemez */
    CHECK(file_size("/dolgu0") == (int)TFS_MAX_FILE);                   /* eski adi yerinde */
    CHECK(free_inodes() == inodes);
    FSCK();
}

static void test_fsck_detects(void)
{
    tfs_inode_t *inodes = (tfs_inode_t *)(void *)(image + TFS_INODE_BLOCK * TFS_BLOCK_SIZE);
    uint8_t saved;
    uint16_t saved16;

    printf("fsck bozulmayi yakaliyor\n");
    setup();
    CHECK(termfs_make_defaults() == 0);
    CHECK(put("/home/a", "0123456789", 10) == 10);
    FSCK();

    saved = image[TFS_BITMAP_BLOCK * TFS_BLOCK_SIZE + 5];               /* bitmap'te fazladan bit */
    image[TFS_BITMAP_BLOCK * TFS_BLOCK_SIZE + 5] |= 0x80;
    CHECK(termfs_check() != 0);
    image[TFS_BITMAP_BLOCK * TFS_BLOCK_SIZE + 5] = saved;
    FSCK();

    saved = image[TFS_BITMAP_BLOCK * TFS_BLOCK_SIZE];                   /* kullanilan blok bos gorunuyor */
    image[TFS_BITMAP_BLOCK * TFS_BLOCK_SIZE] &= (uint8_t)~0x40;
    CHECK(termfs_check() != 0);
    image[TFS_BITMAP_BLOCK * TFS_BLOCK_SIZE] = saved;

    saved16 = inodes[1].block[0];                                       /* iki inode ayni blogu gosteriyor */
    inodes[1].block[0] = inodes[0].block[0];
    CHECK(termfs_check() != 0);
    inodes[1].block[0] = saved16;

    inodes[1].size += TFS_BLOCK_SIZE;                                   /* boyut blok sayisini tutmuyor */
    CHECK(termfs_check() != 0);
    inodes[1].size -= TFS_BLOCK_SIZE;

    saved16 = inodes[2].type;                                           /* girdisi olan inode bos */
    inodes[2].type = TFS_FREE;
    CHECK(termfs_check() != 0);
    inodes[2].type = saved16;

    inodes[40].type = FS_TYPE_FILE;                                     /* sahipsiz inode */
    CHECK(termfs_check() != 0);
    inodes[40].type = TFS_FREE;
    FSCK();
}

/* ---- rastgele islemler, modelle karsilastirma ---- */
#define NPATH 20
#define FUZZ_OPS 30000

static const char *const fz_dirs[4] = { "", "/a", "/a/b", "/c" };
static char    fz_path[NPATH][24];
static int     fz_exists[NPATH];
static uint32_t fz_size[NPATH];
static uint8_t fz_data[NPATH][TFS_MAX_FILE];

static void test_fuzz(void)
{
    static uint8_t chunk[2048];
    struct sys_stat st;
    uint32_t base;
    uint32_t n_write = 0, n_short = 0, n_nospc = 0, n_unlink = 0, n_rename = 0, n_read = 0;

    printf("rastgele islemler (model karsilastirmasi)\n");
    setup();
    CHECK(vfs_mkdir(T, "/a") == 0 && vfs_mkdir(T, "/a/b") == 0 && vfs_mkdir(T, "/c") == 0);
    for (int i = 0; i < NPATH; i++) {
        snprintf(fz_path[i], sizeof fz_path[i], "%s/f%d", fz_dirs[i % 4], i / 4);
    }
    memset(fz_exists, 0, sizeof fz_exists);
    memset(fz_size, 0, sizeof fz_size);
    memset(fz_data, 0, sizeof fz_data);
    base = free_blocks();

    for (uint32_t op = 0; op < FUZZ_OPS && failures == 0; op++) {
        int p = (int)(rnd() % NPATH);
        int q = (int)(rnd() % NPATH);
        uint32_t kind = rnd() % 100u;

        if (kind < 50) {                                /* yaz */
            uint32_t flags = O_WRONLY | O_CREAT;
            uint32_t n = 1u + rnd() % sizeof chunk;
            uint32_t off;
            uint32_t room;
            int fd;
            int r;

            if (rnd() % 8u == 0) {
                flags |= O_TRUNC;
            }
            if (rnd() % 4u == 0) {
                flags |= O_APPEND;
            }
            fd = vfs_open(T, fz_path[p], flags);
            if (fd < 0) {
                CHECK(fd == -E_NOSPC && !fz_exists[p]);         /* inode ya da klasor blogu yok */
                continue;
            }
            fz_exists[p] = 1;
            if (flags & O_TRUNC) {
                memset(fz_data[p], 0, sizeof fz_data[p]);
                fz_size[p] = 0;
            }
            off = fz_size[p];
            if (!(flags & O_APPEND)) {
                off = rnd() % (fz_size[p] + 900u);              /* bazen sonun otesi, bazen sinirin otesi */
                CHECK(vfs_lseek(T, fd, (int32_t)off, SEEK_SET) == (int)off);
            }
            for (uint32_t i = 0; i < n; i++) {
                chunk[i] = (uint8_t)rnd();
            }
            r = vfs_write(T, fd, chunk, n);
            CHECK(vfs_close(T, fd) == 0);
            n_write++;
            if (off >= TFS_MAX_FILE) {
                CHECK(r == -E_FBIG);
                continue;
            }
            room = TFS_MAX_FILE - off;
            if (r == -E_NOSPC) {
                CHECK(free_blocks() < TFS_DIRECT);
                n_nospc++;
                continue;
            }
            CHECK(r > 0 && (uint32_t)r <= n && (uint32_t)r <= room);
            if (r <= 0) {
                continue;
            }
            if ((uint32_t)r < n && (uint32_t)r < room) {
                CHECK(free_blocks() == 0);                      /* kisa yazma yalnizca disk dolunca */
                n_short++;
            }
            memcpy(fz_data[p] + off, chunk, (uint32_t)r);
            if (off + (uint32_t)r > fz_size[p]) {
                fz_size[p] = off + (uint32_t)r;
            }
        } else if (kind < 70) {                         /* oku ve karsilastir */
            if (fz_exists[p]) {
                CHECK(same(fz_path[p], fz_data[p], fz_size[p]));
                n_read++;
            } else {
                CHECK(vfs_open(T, fz_path[p], O_RDONLY) == -E_NOENT);
            }
        } else if (kind < 82) {                         /* sil */
            int r = vfs_unlink(T, fz_path[p]);

            CHECK(r == (fz_exists[p] ? 0 : -E_NOENT));
            fz_exists[p] = 0;
            fz_size[p] = 0;
            memset(fz_data[p], 0, sizeof fz_data[p]);
            n_unlink++;
        } else if (kind < 94) {                         /* tasi */
            int r = vfs_rename(T, fz_path[p], fz_path[q]);

            if (!fz_exists[p]) {
                CHECK(r == -E_NOENT);
            } else if (p == q) {
                CHECK(r == 0);
            } else if (fz_exists[q]) {
                CHECK(r == -E_EXIST);
            } else if (r == -E_NOSPC) {
                CHECK(free_blocks() == 0);              /* hedef klasor buyuyemedi */
            } else {
                CHECK(r == 0);
                fz_exists[q] = 1;
                fz_size[q] = fz_size[p];
                memcpy(fz_data[q], fz_data[p], sizeof fz_data[q]);
                fz_exists[p] = 0;
                fz_size[p] = 0;
                memset(fz_data[p], 0, sizeof fz_data[p]);
                n_rename++;
            }
        } else {                                        /* boyut */
            int r = vfs_stat(T, fz_path[p], &st);

            CHECK(fz_exists[p] ? (r == 0 && st.size == fz_size[p] && st.type == FS_TYPE_FILE)
                               : r == -E_NOENT);
        }
        if (op % 8u == 0) {
            FSCK();
        }
    }

    /* son durum: her dosya modeldekiyle ayni; hepsi silinince disk basa doner */
    FSCK();
    for (int i = 0; i < NPATH; i++) {
        if (fz_exists[i]) {
            CHECK(same(fz_path[i], fz_data[i], fz_size[i]));
            CHECK(vfs_unlink(T, fz_path[i]) == 0);
        }
    }
    CHECK(free_blocks() == base && free_inodes() == 60);
    FSCK();
    printf("  (%u yazma: %u kisa, %u yer yok; %u okuma, %u silme, %u tasima)\n",
           (unsigned)n_write, (unsigned)n_short, (unsigned)n_nospc,
           (unsigned)n_read, (unsigned)n_unlink, (unsigned)n_rename);
    CHECK(n_short > 0 && n_nospc > 0 && n_rename > 100 && n_unlink > 100);      /* zor durumlar gercekten oldu */
}

int main(void)
{
    setvbuf(stdout, 0, _IONBF, 0);
    test_format_mount();
    test_files();
    test_dirs();
    test_rename();
    test_mounts();
    test_full();
    test_fsck_detects();
    test_fuzz();
    printf("%d kontrol, %d hata\n%s: test_termfs\n", checks, failures, failures == 0 ? "PASS" : "FAIL");
    return failures == 0 ? 0 : 1;
}
