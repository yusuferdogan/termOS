/*
 * gfxdev.c — /dev/gfx: grafik komut paketleri (aciklama: include/gfxdev.h)
 *
 * Donanimdan bagimsizdir: surucuye yalnizca gfx_send / gfx_status (drivers/gfx.S)
 * ve os_sleep uzerinden ulasir; PC testlerinde bunlarin sahteleri kullanilir.
 *
 * FIFO'yu tasirmama kurali: FPGA "yaridan fazla dolu" (GFX_ST_HALF) demiyorsa
 * FIFO'da en az 128 bayt bos yer vardir. Her parca en fazla GFX_CHUNK_MAX
 * (120) bayttir ve gonderilmeden once bu bit beklenir.
 */
#include "gfxdev.h"
#include "drivers.h"
#include "kernel_layout.h"

/* kernel.h PC testlerinde derlenmez (TCB ofset denetimleri ARM icindir); gereken tek cagri: */
void os_sleep(uint32_t ms);

static int owner = -1;

int gfx_packet_len(const uint8_t *buf, uint32_t n)
{
    uint32_t len;

    if (n == 0) {
        return -E_INVAL;
    }
    switch (buf[0]) {
    case GPU_OP_GFX_MODE:  len = 2; break;
    case GPU_OP_GFX_CLEAR: len = 2; break;
    case GPU_OP_LINE:      len = 6; break;
    case GPU_OP_TRI:       len = 8; break;
    case GPU_OP_SWAP:      len = 1; break;
    default:
        return -E_INVAL;
    }
    if (len > n) {
        return -E_INVAL;                /* yarim komut */
    }
    if (buf[0] == GPU_OP_GFX_MODE && buf[1] > GFX_MODE_OVERLAY) {
        return -E_INVAL;
    }
    return (int)len;
}

/* mask'teki bitlerin hepsi 0 olana kadar bekler. Son durum; sure dolarsa -E_IO. */
static int wait_clear(uint8_t mask)
{
    for (uint32_t waited = 0; ; waited++) {
        uint8_t st = gfx_status();

        if ((st & mask) == 0) {
            return st;
        }
        if (waited >= GFX_TIMEOUT_MS) {
            return -E_IO;
        }
        os_sleep(1);
    }
}

int gfxdev_open(uint32_t task)
{
    if (owner >= 0) {
        return -E_BUSY;
    }
    owner = (int)task;
    return 0;
}

void gfxdev_close(uint32_t task)
{
    static const uint8_t text_mode[2] = { GPU_OP_GFX_MODE, GFX_MODE_TEXT };

    (void)task;
    if (owner >= 0) {
        gfx_send(text_mode, sizeof text_mode);
        owner = -1;
    }
}

int gfxdev_owner(void)
{
    return owner;
}

int gfxdev_write(const void *buf, uint32_t n)
{
    const uint8_t *p = buf;
    uint32_t pos = 0;

    /* 1. gecis: tamami gecerli mi */
    while (pos < n) {
        int len = gfx_packet_len(p + pos, n - pos);

        if (len < 0) {
            return len;
        }
        pos += (uint32_t)len;
    }
    /* 2. gecis: tam komutlardan olusan parcalar */
    pos = 0;
    while (pos < n) {
        uint32_t chunk = 0;
        int r;

        while (pos + chunk < n) {
            uint32_t len = (uint32_t)gfx_packet_len(p + pos + chunk, n - pos - chunk);

            if (chunk + len > GFX_CHUNK_MAX) {
                break;
            }
            chunk += len;
        }
        r = wait_clear(GFX_ST_HALF);
        if (r < 0) {
            return r;
        }
        gfx_send(p + pos, chunk);
        pos += chunk;
    }
    return (int)n;
}

int gfxdev_read(void *buf, uint32_t n)
{
    int r;

    if (n == 0) {
        return 0;
    }
    r = wait_clear(GFX_ST_SWAP | GFX_ST_BUSY);
    if (r < 0) {
        return r;
    }
    *(uint8_t *)buf = (uint8_t)r;
    return 1;
}
