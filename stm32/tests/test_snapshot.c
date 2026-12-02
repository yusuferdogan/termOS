/*
 * test_snapshot.c — kalici kayit mantiginin (fs/snapshot.c) PC testleri
 *
 * Sahte flash gercek flash'in kurallarini uygular:
 *   - silme butun yuvayi 0xFF yapar,
 *   - yazma bitleri yalnizca 1'den 0'a cevirebilir (silinmemis yere yazmak
 *     veriyi bozar, tipki gercekte oldugu gibi),
 *   - "guc kesintisi": belirlenen sayida 4 baytlik sozcuk yazildiktan (ya da
 *     silme yarida kaldiktan) sonra aygit olur; sonraki islemler hata doner.
 *
 * En onemli test: kaydin HER noktasinda guc kesilir ve her seferinde acilista
 * onceki kaydin eksiksiz geri geldigi dogrulanir.
 *
 * Calistirma: stm32 klasorunde "make test".
 */
#include <stdio.h>
#include <string.h>
#include "snapshot.h"

static int checks;
static int failures;

#define CHECK(cond) \
    do { checks++; if (!(cond)) { failures++; \
         printf("  FAIL %s:%d  %s\n", __FILE__, __LINE__, #cond); } } while (0)

#define T 0

/* ---------------------------------------------------------------- sahte flash */
static uint8_t  flash[SNAP_SLOTS][SNAP_SIZE];
static uint8_t  flash_keep[SNAP_SLOTS][SNAP_SIZE];      /* flash'in bir andaki kopyasi */
static long     budget;                 /* kalan sozcuk yazma hakki; < 0 = sinirsiz */
static int      dead;                   /* guc kesildi */
static int      n_erase[SNAP_SLOTS];
static int      n_write_words;
static long     flip_on_write;          /* > 0: yazilan N. sozcugun bir bitini boz (hatali hucre) */
static int      fail_erase;

static int fk_erase(uint32_t slot)
{
    if (dead || fail_erase) {
        return -1;
    }
    if (budget == 0) {                  /* silme yarida kesildi: yuvanin yarisi silinmis */
        memset(flash[slot], 0xFF, SNAP_SIZE / 2);
        dead = 1;
        return -1;
    }
    if (budget > 0) {
        budget--;                       /* silme bir "adim" sayilir */
    }
    memset(flash[slot], 0xFF, SNAP_SIZE);
    n_erase[slot]++;
    return 0;
}

static int fk_write(uint32_t slot, uint32_t off, const void *data, uint32_t n)
{
    const uint8_t *src = data;

    if (dead || (off & 3u) != 0 || (n & 3u) != 0 || off + n > SNAP_SIZE) {
        return -1;
    }
    for (uint32_t i = 0; i < n; i += 4) {
        if (budget == 0) {
            dead = 1;                   /* guc tam bu sozcukten once kesildi */
            return -1;
        }
        if (budget > 0) {
            budget--;
        }
        for (uint32_t k = 0; k < 4; k++) {
            flash[slot][off + i + k] &= src[i + k];     /* yalnizca 1 -> 0 */
        }
        if (flip_on_write > 0 && --flip_on_write == 0) {
            flash[slot][off + i] ^= 0x10;
        }
        n_write_words++;
    }
    return 0;
}

static void fk_read(uint32_t slot, uint32_t off, void *buf, uint32_t n)
{
    memcpy(buf, flash[slot] + off, n);
}

static const snap_dev_t dev = { fk_erase, fk_write, fk_read };

static void power_on(void)
{
    dead = 0;
    budget = -1;
    flip_on_write = 0;
    fail_erase = 0;
}

static void flash_blank(void)
{
    memset(flash, 0xFF, sizeof flash);
    memset(n_erase, 0, sizeof n_erase);
    n_write_words = 0;
    power_on();
    (void)snap_load(&dev, 0);           /* bos flash: kayit durumunu da sifirlar (image'a dokunulmaz) */
}

/* ---------------------------------------------------------------- dosya sistemi */
static _Alignas(8) uint8_t image[TFS_IMAGE_SIZE];
static _Alignas(8) uint8_t loaded[TFS_IMAGE_SIZE];
static _Alignas(8) uint8_t keep[4][TFS_IMAGE_SIZE];     /* onceki durumlarin kopyalari */

static void fs_new(void)
{
    vfs_init();
    termfs_format(image);
    CHECK(termfs_mount(image) == 0);
    CHECK(termfs_make_defaults() == 0);
    CHECK(vfs_mount_root(&termfs_ops, TFS_ROOT_INO) == 0);
}

static void put(const char *path, const char *text)
{
    int fd = vfs_open(T, path, O_WRONLY | O_CREAT | O_TRUNC);

    CHECK(fd >= 0);
    CHECK(vfs_write(T, fd, text, (uint32_t)strlen(text)) == (int)strlen(text));
    CHECK(vfs_close(T, fd) == 0);
}

static int has(const char *path, const char *text)
{
    char buf[64];
    int fd = vfs_open(T, path, O_RDONLY);
    int n;

    if (fd < 0) {
        return 0;
    }
    n = vfs_read(T, fd, buf, sizeof buf);
    (void)vfs_close(T, fd);
    return n == (int)strlen(text) && memcmp(buf, text, (size_t)n) == 0;
}

/* "Reset": flash'tan baska bir tampona yukle ve onu kullanima al. */
static int reboot(void)
{
    int r;

    power_on();
    memset(loaded, 0x55, sizeof loaded);
    vfs_init();
    r = snap_load(&dev, loaded);
    if (r == 0) {
        CHECK(vfs_mount_root(&termfs_ops, TFS_ROOT_INO) == 0);
    }
    return r;
}

/* ---------------------------------------------------------------- testler */

static void test_crc(void)
{
    printf("CRC32\n");
    CHECK(snap_crc32("123456789", 9) == 0xCBF43926u);   /* standart denetim degeri */
    CHECK(snap_crc32("", 0) == 0);
    CHECK(snap_crc32("a", 1) == 0xE8B7BE43u);
}

static void test_basic(void)
{
    snap_info_t info;

    printf("kaydet / yukle\n");
    flash_blank();
    CHECK(reboot() == -E_NOENT);                        /* bos flash: kayit yok */
    snap_info(&info);
    CHECK(info.slot == -1 && !info.valid[0] && !info.valid[1]);

    fs_new();
    put("/home/a.txt", "birinci");
    CHECK(snap_save(&dev, image) == 0);
    snap_info(&info);
    CHECK(info.slot == 0 && info.seq == 1 && info.valid[0] && !info.valid[1]);
    CHECK(n_erase[0] == 1 && n_erase[1] == 0);
    CHECK(n_write_words == (int)(SNAP_SIZE / 4));
    CHECK(memcmp(flash[0], "TSNP", 4) == 0);

    CHECK(snap_save(&dev, image) == 1);                 /* degisiklik yok: yazilmaz */
    CHECK(n_erase[0] == 1 && n_erase[1] == 0);

    CHECK(reboot() == 0);
    CHECK(memcmp(loaded, image, sizeof image) == 0);    /* bayt bayt ayni */
    CHECK(has("/home/a.txt", "birinci") && has("/etc/rc", "") == 0);
    snap_info(&info);
    CHECK(info.slot == 0 && info.seq == 1);
    CHECK(snap_save(&dev, loaded) == 1);                /* yuklenen de "degismemis" sayilir */

    /* ikinci kayit oteki yuvaya, ucuncu yine ilkine: hep eski olanin ustune */
    put("/home/a.txt", "ikinci");
    CHECK(snap_save(&dev, loaded) == 0);
    snap_info(&info);
    CHECK(info.slot == 1 && info.seq == 2 && info.valid[0] && info.valid[1]);
    CHECK(n_erase[0] == 1 && n_erase[1] == 1);
    put("/home/b.txt", "ucuncu");
    CHECK(snap_save(&dev, loaded) == 0);
    snap_info(&info);
    CHECK(info.slot == 0 && info.seq == 3 && info.slot_seq[0] == 3 && info.slot_seq[1] == 2);
    CHECK(n_erase[0] == 2 && n_erase[1] == 1);

    CHECK(reboot() == 0);                               /* en yeni (sira 3) yuklenir */
    CHECK(has("/home/a.txt", "ikinci") && has("/home/b.txt", "ucuncu"));
    snap_info(&info);
    CHECK(info.slot == 0 && info.seq == 3);
}

static void test_corruption(void)
{
    snap_info_t info;
    uint8_t saved;

    printf("bozuk kayit\n");
    flash_blank();
    fs_new();
    put("/home/a.txt", "eski");
    CHECK(snap_save(&dev, image) == 0);                 /* yuva 0, sira 1 */
    put("/home/a.txt", "yeni");
    CHECK(snap_save(&dev, image) == 0);                 /* yuva 1, sira 2 */

    /* en yeni kaydin goruntusunde tek bit bozuk: eskiye donulur */
    flash[1][SNAP_DATA_OFFSET + 3000] ^= 0x04;
    CHECK(reboot() == 0 && has("/home/a.txt", "eski"));
    snap_info(&info);
    CHECK(info.slot == 0 && info.seq == 1 && !info.valid[1]);
    flash[1][SNAP_DATA_OFFSET + 3000] ^= 0x04;
    CHECK(reboot() == 0 && has("/home/a.txt", "yeni"));

    /* baslik alanlari */
    saved = flash[1][0];
    flash[1][0] = 'X';                                  /* magic */
    CHECK(reboot() == 0 && has("/home/a.txt", "eski"));
    flash[1][0] = saved;
    saved = flash[1][8];
    flash[1][8] ^= 0x01;                                /* uzunluk */
    CHECK(reboot() == 0 && has("/home/a.txt", "eski"));
    flash[1][8] = saved;
    saved = flash[1][12];
    flash[1][12] ^= 0x80;                               /* CRC */
    CHECK(reboot() == 0 && has("/home/a.txt", "eski"));
    flash[1][12] = saved;
    CHECK(reboot() == 0 && has("/home/a.txt", "yeni"));

    /* bozuk yuvadan sonra kayit: bozuk olanin ustune yazilir, saglam olan korunur */
    flash[1][SNAP_DATA_OFFSET + 10] ^= 0xFF;
    CHECK(reboot() == 0 && has("/home/a.txt", "eski"));
    put("/home/a.txt", "kurtarildi");
    CHECK(snap_save(&dev, loaded) == 0);
    snap_info(&info);
    CHECK(info.slot == 1 && info.seq == 2 && info.valid[0]);
    CHECK(reboot() == 0 && has("/home/a.txt", "kurtarildi"));

    /* ikisi de bozuk: kayit yok */
    flash[0][SNAP_DATA_OFFSET + 99] ^= 0x01;
    flash[1][SNAP_DATA_OFFSET + 99] ^= 0x01;
    CHECK(reboot() == -E_NOENT);
    snap_info(&info);
    CHECK(info.slot == -1);

    /* CRC'si dogru ama icerigi tutarsiz bir dosya sistemi: fsck reddeder, eskiye donulur */
    flash_blank();
    fs_new();
    put("/home/a.txt", "saglam");
    CHECK(snap_save(&dev, image) == 0);
    memcpy(keep[0], image, sizeof image);
    image[TFS_BITMAP_BLOCK * TFS_BLOCK_SIZE + 6] |= 0x10;      /* bitmap'te sahipsiz blok */
    CHECK(termfs_check() != 0);
    CHECK(snap_save(&dev, image) == 0);                 /* kaydeden icerige bakmaz */
    CHECK(reboot() == 0 && has("/home/a.txt", "saglam"));
    CHECK(memcmp(loaded, keep[0], sizeof loaded) == 0);
    snap_info(&info);
    CHECK(info.slot == 0 && !info.valid[1]);
}

static void test_device_errors(void)
{
    snap_info_t info;

    printf("aygit hatalari\n");
    flash_blank();
    fs_new();
    put("/home/a.txt", "ilk");
    CHECK(snap_save(&dev, image) == 0);
    put("/home/a.txt", "ikinci");

    fail_erase = 1;                                     /* silinemedi */
    CHECK(snap_save(&dev, image) == -E_IO);
    fail_erase = 0;
    snap_info(&info);
    CHECK(info.slot == 0 && info.seq == 1);             /* durum degismedi */

    flip_on_write = 1;                                  /* hucre yanlis yazildi: dogrulama yakalar */
    CHECK(snap_save(&dev, image) == -E_IO);
    snap_info(&info);
    CHECK(info.slot == 0 && info.seq == 1 && !info.valid[1]);
    CHECK(reboot() == 0 && has("/home/a.txt", "ilk"));  /* eski kayit yerinde */

    /* basligin son sozcugu (CRC) yanlis yazildi: baslik da geri okunup denetlenir */
    put("/home/a.txt", "ikinci");
    flip_on_write = (long)(TFS_IMAGE_SIZE / 4) + 4;
    CHECK(snap_save(&dev, loaded) == -E_IO);
    snap_info(&info);
    CHECK(info.slot == 0 && info.seq == 1);
    CHECK(reboot() == 0 && has("/home/a.txt", "ilk"));

    put("/home/a.txt", "ikinci");                       /* sonraki deneme basarili */
    CHECK(snap_save(&dev, loaded) == 0);
    CHECK(reboot() == 0 && has("/home/a.txt", "ikinci"));
}

/* Kaydin her adiminda guc kesilir. Adimlar: 1 silme + SNAP_SIZE / 4 sozcuk. */
static void test_power_cut(void)
{
    const long steps = 1 + (long)(SNAP_SIZE / 4);
    snap_info_t info;
    long cut;
    int n_old = 0;
    int n_new = 0;

    printf("guc kesintisi (kaydin her adiminda)\n");
    flash_blank();
    fs_new();
    put("/home/a.txt", "A durumu");
    CHECK(snap_save(&dev, image) == 0);                 /* yuva 0 */
    put("/home/a.txt", "B durumu");
    CHECK(snap_save(&dev, image) == 0);                 /* yuva 1: en yeni, saglam */
    memcpy(flash_keep, flash, sizeof flash);
    memcpy(keep[2], image, sizeof image);               /* B durumunun goruntusu */
    put("/home/a.txt", "C durumu");
    put("/home/yeni.txt", "C ile gelen dosya");
    memcpy(keep[3], image, sizeof image);               /* C durumunun goruntusu */

    for (cut = 0; cut <= steps && failures == 0; cut += (cut < 40 || cut > steps - 40) ? 1 : 97) {
        memcpy(flash, flash_keep, sizeof flash);        /* her denemede ayni baslangic */
        CHECK(reboot() == 0);                           /* B yuklu, yuva 1 en yeni */
        budget = cut;
        CHECK(snap_save(&dev, keep[3]) == (cut >= steps ? 0 : -E_IO));
        snap_info(&info);
        CHECK(info.valid[0] == (cut >= steps));         /* yarim yuva hemen gecersiz sayilir */
        CHECK(reboot() == 0);                           /* ne olursa olsun acilir */
        if (cut >= steps) {
            CHECK(memcmp(loaded, keep[3], sizeof loaded) == 0);         /* kayit tamamlandi: C */
            n_new++;
        } else {
            CHECK(memcmp(loaded, keep[2], sizeof loaded) == 0);         /* yarim kaldi: eksiksiz B */
            snap_info(&info);
            CHECK(info.slot == 1 && info.seq == 2 && !info.valid[0]);
            n_old++;
            /* kesintiden sonraki ilk kayit yarim kalan yuvayi kullanir ve basarir */
            CHECK(snap_save(&dev, keep[3]) == 0);
            CHECK(reboot() == 0 && memcmp(loaded, keep[3], sizeof loaded) == 0);
            snap_info(&info);
            CHECK(info.slot == 0 && info.seq == 3);
        }
    }
    CHECK(n_new == 1 && n_old > 100);
    printf("  (%d kesinti noktasi denendi)\n", n_old);

    /* ilk kayit sirasinda kesinti (hic gecerli kayit yokken): kayit yok sayilir */
    flash_blank();
    fs_new();
    budget = 5000;
    CHECK(snap_save(&dev, image) == -E_IO);
    CHECK(reboot() == -E_NOENT);
    /* basligin ortasinda kesinti: magic ve sira yazildi, CRC yazilmadi */
    flash_blank();
    fs_new();
    budget = steps - 2;
    CHECK(snap_save(&dev, image) == -E_IO);
    CHECK(memcmp(flash[0], "TSNP", 4) == 0);
    CHECK(reboot() == -E_NOENT);
}

static void test_many(void)
{
    char text[32];
    snap_info_t info;

    printf("art arda kayitlar\n");
    flash_blank();
    fs_new();
    memcpy(loaded, image, sizeof image);
    CHECK(termfs_mount(loaded) == 0);
    for (int i = 1; i <= 25; i++) {
        snprintf(text, sizeof text, "surum %d", i);
        put("/home/v.txt", text);
        CHECK(snap_save(&dev, loaded) == 0);
        snap_info(&info);
        CHECK(info.seq == (uint32_t)i && info.slot == (i + 1) % 2);
        CHECK(reboot() == 0 && has("/home/v.txt", text));
        CHECK(termfs_check() == 0);
    }
    CHECK(n_erase[0] == 13 && n_erase[1] == 12);        /* yipranma iki yuvaya esit dagilir */
}

int main(void)
{
    setvbuf(stdout, 0, _IONBF, 0);
    test_crc();
    test_basic();
    test_corruption();
    test_device_errors();
    test_power_cut();
    test_many();
    printf("%d kontrol, %d hata\n%s: test_snapshot\n", checks, failures, failures == 0 ? "PASS" : "FAIL");
    return failures == 0 ? 0 : 1;
}
