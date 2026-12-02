/*
 * persist.c — kalici kaydin kart tarafi: snapshot.c'yi flash surucusune baglar
 *
 *   yuva 0 = flash sektor 10 (0x080C0000), yuva 1 = sektor 11 (0x080E0000)
 *
 * fs_sync()     goruntu son kayittan beri degistiyse flash'a yazar. sys_sync ve
 *               otomatik kayit gorevi bunu cagirir.
 * sync_task     saniyede bir bakar; goruntu "kirli" ise ve son degisiklikten
 *               beri SYNC_QUIET_MS gectiyse fs_sync cagirir. Bekleme, art arda
 *               yazmalarda flash'i her seferinde silmemek icindir (sektor
 *               omru ~10 bin silme).
 *
 * Kayit sirasinda sektor silinir (~1-2 s) ve bu surede butun sistem durur
 * (bkz. drivers/flash.S). Kullanici bunu gorsun diye ekranin sag ust kosesine
 * "[SYNC]" yazilir ve turuncu LED yanar. Ekranda ayri bir durum satiri
 * olmadigi icin isaret konsolun ilk satirinin son 6 hucresine yazilir ve
 * kayit bitince boslukla silinir.
 *
 * Sure islemcinin cevrim sayaciyla olculur: silme sirasinda SysTick kesmeleri
 * kactigi icin os_uptime_ms kayit basina ~1-2 s geri kalir.
 */
#include "drivers.h"
#include "fs_dev.h"
#include "kernel.h"
#include "snapshot.h"

#define SYNC_POLL_MS    1000u
#define SYNC_QUIET_MS   30000u          /* son degisiklikten sonra beklenen sure */
#define MARK_X          74u
#define MARK_Y          0u
#define MARK_LEN        6u
#define MARK_ATTR       0x60u           /* sari zemin, siyah yazi */
#define NORMAL_ATTR     0x07u

static const uint32_t slot_addr[SNAP_SLOTS]   = { FLASH_FS_ADDR_A, FLASH_FS_ADDR_B };
static const uint32_t slot_sector[SNAP_SLOTS] = { FLASH_FS_SECTOR_A, FLASH_FS_SECTOR_B };

static uint32_t cycles_per_ms;
static uint32_t synced_gen;             /* son kayit / yukleme anindaki termfs_generation */
static int      clean;                  /* 1: synced_gen gecerli */
static persist_stats_t stats;

static int dev_erase(uint32_t slot)
{
    return flash_erase_sector(slot_sector[slot]);
}

static int dev_write(uint32_t slot, uint32_t off, const void *data, uint32_t n)
{
    return flash_write(slot_addr[slot] + off, data, n / 4u);
}

static void dev_read(uint32_t slot, uint32_t off, void *buf, uint32_t n)
{
    const uint8_t *src = (const uint8_t *)(slot_addr[slot] + off);     /* flash bellege eslenmistir */
    uint8_t *dst = buf;

    while (n-- > 0) {
        *dst++ = *src++;
    }
}

static const snap_dev_t flash_dev = { dev_erase, dev_write, dev_read };

int persist_load(void *image, uint32_t core_hz)
{
    int r;

    cycles_per_ms = core_hz / 1000u;
    flash_init();
    r = snap_load(&flash_dev, image);
    clean = (r == 0);
    synced_gen = termfs_generation();
    stats.loaded = (r == 0);
    return r;
}

void persist_get(persist_stats_t *out)
{
    snap_info_t info;

    snap_info(&info);
    *out = stats;
    out->slot = info.slot;
    out->seq = info.seq;
    out->dirty = !(clean && synced_gen == termfs_generation());
}

int fs_sync(void)
{
    static const char mark[MARK_LEN + 1] = "[SYNC]";
    static const char blank[MARK_LEN + 1] = "      ";
    uint32_t orange;
    uint32_t gen;
    uint32_t t0;
    int r;

    fs_lock_take();                     /* kayit boyunca goruntu degismemeli */
    gen = termfs_generation();
    if (clean && gen == synced_gen) {
        fs_lock_give();
        return 1;                       /* degisiklik yok */
    }
    orange = led_get(LED_ORANGE);
    led_on(LED_ORANGE);
    gpu_write(MARK_X, MARK_Y, MARK_ATTR, mark, MARK_LEN);
    t0 = cyc_read();
    r = snap_save(&flash_dev, fs_image());
    stats.last_ms = (cyc_read() - t0) / cycles_per_ms;
    gpu_write(MARK_X, MARK_Y, NORMAL_ATTR, blank, MARK_LEN);
    if (!orange) {
        led_off(LED_ORANGE);
    }
    if (r >= 0) {
        clean = 1;
        synced_gen = gen;
    }
    if (r == 0) {
        stats.writes++;
    } else if (r < 0) {
        stats.errors++;
    }
    stats.last_result = r;
    fs_lock_give();
    return r;
}

void sync_task(void *arg)
{
    uint32_t seen = termfs_generation();
    uint32_t quiet = 0;                 /* son degisiklikten beri gecen sure */

    (void)arg;
    for (;;) {
        uint32_t gen;

        os_sleep(SYNC_POLL_MS);
        gen = termfs_generation();
        if (gen != seen) {
            seen = gen;
            quiet = 0;
            continue;
        }
        if (clean && gen == synced_gen) {
            quiet = 0;
            continue;
        }
        quiet += SYNC_POLL_MS;
        if (quiet >= SYNC_QUIET_MS) {
            (void)fs_sync();
            quiet = 0;                  /* basarisiz olduysa 30 s sonra yeniden dener */
        }
    }
}
