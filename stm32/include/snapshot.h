/*
 * snapshot.h — TermFS goruntusunun kalici kaydi (fs/snapshot.c; donanimdan
 * bagimsiz, PC'de sahte bir flash ile sinanir)
 *
 * Iki "yuva" (kartta flash sektor 10 ve 11) vardir. Her kayit sirayla eski
 * olan yuvaya yazilir; boylece yazma yarida kesilse bile onceki kayit oteki
 * yuvada saglam durur. Yuvanin duzeni:
 *
 *   ofset 0    baslik: magic "TSNP", sira no, uzunluk, CRC32 (goruntunun)
 *   ofset 16   goruntu (TFS_IMAGE_SIZE bayt)
 *
 * Baslik EN SON yazilir: baslik yoksa ya da CRC tutmuyorsa kayit gecersizdir.
 * Ayrinti: docs/TERMFS.md bolum 6.
 */
#ifndef SNAPSHOT_H
#define SNAPSHOT_H

#include <stdint.h>
#include "termfs.h"

#define SNAP_SLOTS          2u
#define SNAP_HEADER_SIZE    16u
#define SNAP_DATA_OFFSET    SNAP_HEADER_SIZE
#define SNAP_SIZE           (SNAP_DATA_OFFSET + TFS_IMAGE_SIZE)

/* Aygit arayuzu: kartta flash surucusu, testlerde bellekteki sahte flash.
 * off ve n her zaman 4'un katidir. erase ve write 0 (basari) ya da negatif doner. */
typedef struct {
    int  (*erase)(uint32_t slot);
    int  (*write)(uint32_t slot, uint32_t off, const void *data, uint32_t n);
    void (*read)(uint32_t slot, uint32_t off, void *buf, uint32_t n);
} snap_dev_t;

typedef struct {
    int      slot;                      /* gecerli en yeni kaydin yuvasi; yoksa -1 */
    uint32_t seq;                       /* onun sira numarasi (yoksa 0) */
    uint32_t crc;                       /* onun goruntu CRC'si */
    uint8_t  valid[SNAP_SLOTS];         /* son taramada yuvadaki kayit gecerli miydi */
    uint32_t slot_seq[SNAP_SLOTS];
} snap_info_t;

/* Yuvalari tarar; gecerli (CRC + fsck) en yeni kaydi image'a yukler ve mount eder.
 * 0 = yuklendi; -E_NOENT = gecerli kayit yok (image'in icerigi belirsizdir). */
int  snap_load(const snap_dev_t *dev, void *image);
/* Goruntuyu eski yuvaya yazar ve geri okuyup dogrular.
 * 0 = yazildi; 1 = son kayitla ayni, yazilmadi; -E_IO = yazilamadi (onceki kayit durur). */
int  snap_save(const snap_dev_t *dev, const void *image);
void snap_info(snap_info_t *info);
uint32_t snap_crc32(const void *data, uint32_t n);

#endif /* SNAPSHOT_H */
