/*
 * snapshot.c — TermFS goruntusunun iki yuvali kalici kaydi (bkz. snapshot.h)
 *
 * Guc kesintisine dayaniklilik iki kurala dayanir:
 *   1. Yeni kayit her zaman, gecerli en yeni kaydin DURMADIGI yuvaya yazilir.
 *      Yazma hangi anda kesilirse kesilsin onceki kayit bozulmaz.
 *   2. Baslik en son yazilir ve goruntunun CRC'sini tasir. Yarim yazilmis bir
 *      yuvada ya baslik yoktur ya da CRC tutmaz: acilista gecersiz sayilir.
 *
 * Acilista CRC'si tutan kayit ayrica dosya sistemi denetiminden (fsck) gecer;
 * tutarsizsa oteki yuvaya bakilir.
 */
#include "snapshot.h"

#define CHUNK       256u                /* okuma / karsilastirma tamponu (yiginda) */
#define CRC_POLY    0xEDB88320u         /* CRC-32 (IEEE 802.3), ters bit sirasi */
#define CRC_INIT    0xFFFFFFFFu

typedef struct {
    char     magic[4];                  /* "TSNP" */
    uint32_t seq;
    uint32_t length;
    uint32_t crc;
} snap_header_t;

_Static_assert(sizeof(snap_header_t) == SNAP_HEADER_SIZE, "baslik 16 bayt");

/* snap_load her seyden once cagrilir ve durumu kurar (slot = -1: kayit yok).
 * Baslangic degeri verilmedi: kart tarafinda .data bolumu kullanilmiyor. */
static snap_info_t state;

static uint32_t crc_update(uint32_t crc, const uint8_t *data, uint32_t n)
{
    while (n-- > 0) {
        crc ^= *data++;
        for (uint32_t bit = 0; bit < 8; bit++) {
            crc = (crc >> 1) ^ ((crc & 1u) ? CRC_POLY : 0u);
        }
    }
    return crc;
}

uint32_t snap_crc32(const void *data, uint32_t n)
{
    return ~crc_update(CRC_INIT, data, n);
}

void snap_info(snap_info_t *info)
{
    *info = state;
}

/* Yuvadaki kayit gecerli mi: magic, uzunluk ve goruntunun CRC'si. */
static int slot_valid(const snap_dev_t *dev, uint32_t slot, snap_header_t *h)
{
    uint8_t  buf[CHUNK];
    uint32_t crc = CRC_INIT;

    dev->read(slot, 0, h, sizeof *h);
    if (h->magic[0] != 'T' || h->magic[1] != 'S' || h->magic[2] != 'N' || h->magic[3] != 'P' ||
        h->length != TFS_IMAGE_SIZE) {
        return 0;
    }
    for (uint32_t off = 0; off < TFS_IMAGE_SIZE; off += CHUNK) {
        dev->read(slot, SNAP_DATA_OFFSET + off, buf, CHUNK);
        crc = crc_update(crc, buf, CHUNK);
    }
    return ~crc == h->crc;
}

int snap_load(const snap_dev_t *dev, void *image)
{
    snap_header_t h[SNAP_SLOTS];
    uint32_t first;

    state.slot = -1;
    state.seq = 0;
    state.crc = 0;
    for (uint32_t s = 0; s < SNAP_SLOTS; s++) {
        state.valid[s] = (uint8_t)slot_valid(dev, s, &h[s]);
        state.slot_seq[s] = state.valid[s] ? h[s].seq : 0;
    }
    /* once sira numarasi buyuk olan; o tutarsiz cikarsa oteki */
    first = (state.valid[1] && (!state.valid[0] || h[1].seq > h[0].seq)) ? 1u : 0u;
    for (uint32_t k = 0; k < SNAP_SLOTS; k++) {
        uint32_t s = first ^ k;

        if (!state.valid[s]) {
            continue;
        }
        dev->read(s, SNAP_DATA_OFFSET, image, TFS_IMAGE_SIZE);
        if (termfs_mount(image) == 0 && termfs_check() == 0) {
            state.slot = (int)s;
            state.seq = h[s].seq;
            state.crc = h[s].crc;
            return 0;
        }
        state.valid[s] = 0;             /* CRC tutuyor ama icerik bozuk bir dosya sistemi */
    }
    return -E_NOENT;
}

int snap_save(const snap_dev_t *dev, const void *image)
{
    uint8_t  buf[CHUNK];
    snap_header_t h;
    snap_header_t back;
    const uint8_t *src = image;
    uint32_t slot = (state.slot == 0) ? 1u : 0u;        /* en yeni kaydin durmadigi yuva */

    h.magic[0] = 'T';
    h.magic[1] = 'S';
    h.magic[2] = 'N';
    h.magic[3] = 'P';
    h.seq = state.seq + 1u;
    h.length = TFS_IMAGE_SIZE;
    h.crc = snap_crc32(image, TFS_IMAGE_SIZE);
    if (state.slot >= 0 && h.crc == state.crc) {
        return 1;                       /* icerik son kayitla ayni: flash'i yipratma */
    }

    state.valid[slot] = 0;              /* bu andan sonra yuvadaki eski kayit yok */
    state.slot_seq[slot] = 0;
    if (dev->erase(slot) < 0) {
        return -E_IO;
    }
    if (dev->write(slot, SNAP_DATA_OFFSET, image, TFS_IMAGE_SIZE) < 0) {
        return -E_IO;
    }
    for (uint32_t off = 0; off < TFS_IMAGE_SIZE; off += CHUNK) {       /* geri oku, karsilastir */
        dev->read(slot, SNAP_DATA_OFFSET + off, buf, CHUNK);
        for (uint32_t i = 0; i < CHUNK; i++) {
            if (buf[i] != src[off + i]) {
                return -E_IO;
            }
        }
    }
    if (dev->write(slot, 0, &h, sizeof h) < 0) {        /* baslik en son: kaydi gecerli kilar */
        return -E_IO;
    }
    dev->read(slot, 0, &back, sizeof back);
    if (back.seq != h.seq || back.length != h.length || back.crc != h.crc ||
        back.magic[0] != 'T' || back.magic[1] != 'S' || back.magic[2] != 'N' || back.magic[3] != 'P') {
        return -E_IO;
    }
    state.slot = (int)slot;
    state.seq = h.seq;
    state.crc = h.crc;
    state.valid[slot] = 1;
    state.slot_seq[slot] = h.seq;
    return 0;
}
