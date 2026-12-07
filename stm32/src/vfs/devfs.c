/*
 * devfs.c — /dev: aygitlar dosya olarak
 *
 *   /dev/tty     konsol (ekran + klavye; fd 0, 1, 2 buraya aciktir)
 *   /dev/null    yazilan atilir, okuyunca hep "dosya sonu"
 *   /dev/led_green | led_orange | led_red | led_blue
 *                yaz "on" / "off" (ya da "1" / "0"): LED'i yakar / sondurur
 *                oku: "on\n" ya da "off\n"
 *
 *   /dev/gfx     grafik komut paketleri (ayrinti: include/gfxdev.h)
 *                yaz: GFX_MODE / GFX_CLEAR / LINE / TRI / SWAP baytlari
 *                oku: cizim ve SWAP bitene kadar bekler, 1 durum bayti verir
 *
 * ino = tablodaki sira + 1; 0 klasorun kendisidir.
 * Ileride eklenecek: accel (surucusu yazilinca).
 */
#include "fs_dev.h"
#include "drivers.h"
#include "gfxdev.h"
#include "tty.h"

enum { DEV_TTY, DEV_NULL, DEV_LED, DEV_GFX };

static const struct {
    const char *name;
    uint8_t     kind;
    uint8_t     arg;            /* DEV_LED: LED numarasi */
} nodes[] = {
    { "tty",        DEV_TTY,  0 },
    { "null",       DEV_NULL, 0 },
    { "led_green",  DEV_LED,  LED_GREEN },
    { "led_orange", DEV_LED,  LED_ORANGE },
    { "led_red",    DEV_LED,  LED_RED },
    { "led_blue",   DEV_LED,  LED_BLUE },
    { "gfx",        DEV_GFX,  0 },
};
#define NODE_COUNT (sizeof nodes / sizeof nodes[0])

static int name_eq(const char *a, const char *b)
{
    while (*a != '\0' && *a == *b) {
        a++;
        b++;
    }
    return *a == *b;
}

int fs_read_slice(const char *text, uint32_t len, uint32_t off, void *buf, uint32_t n)
{
    char    *out = buf;
    uint32_t count = 0;

    while (off + count < len && count < n) {
        out[count] = text[off + count];
        count++;
    }
    return (int)count;
}

static int dev_lookup(uint32_t dir, const char *name, uint32_t *ino)
{
    if (dir != DEVFS_ROOT) {
        return -E_NOTDIR;
    }
    for (uint32_t i = 0; i < NODE_COUNT; i++) {
        if (name_eq(nodes[i].name, name)) {
            *ino = i + 1;
            return 0;
        }
    }
    return -E_NOENT;
}

static int dev_read(uint32_t ino, uint32_t off, void *buf, uint32_t n)
{
    if (ino == DEVFS_ROOT || ino > NODE_COUNT) {
        return -E_NOENT;
    }
    switch (nodes[ino - 1].kind) {
    case DEV_TTY:
        return tty_read(buf, n);        /* veri gelene kadar bekler */
    case DEV_GFX:
        return gfxdev_read(buf, n);     /* cizim + SWAP bitene kadar bekler */
    case DEV_LED:
        return led_get(nodes[ino - 1].arg) ? fs_read_slice("on\n", 3, off, buf, n)
                                           : fs_read_slice("off\n", 4, off, buf, n);
    default:
        return 0;                       /* null: hemen dosya sonu */
    }
}

/* "on", "off", "1", "0"; sonda satir sonu / bosluk olabilir. 1 / 0, taninmazsa -1.
 * Yalnizca satir sonu / bosluk: 2 (bir sey yapma). shell'in echo'su "on" ile "\n"i
 * ayri yazdigi icin ikinci yazma hata vermemeli. */
static int parse_on_off(const char *s, uint32_t n)
{
    while (n > 0 && (s[n - 1] == '\n' || s[n - 1] == '\r' || s[n - 1] == ' ')) {
        n--;
    }
    if (n == 0) {
        return 2;
    }
    if (n == 2 && s[0] == 'o' && s[1] == 'n') {
        return 1;
    }
    if (n == 3 && s[0] == 'o' && s[1] == 'f' && s[2] == 'f') {
        return 0;
    }
    if (n == 1 && (s[0] == '1' || s[0] == '0')) {
        return s[0] == '1';
    }
    return -1;
}

static int dev_write(uint32_t ino, uint32_t off, const void *buf, uint32_t n)
{
    int v;

    (void)off;
    if (ino == DEVFS_ROOT || ino > NODE_COUNT) {
        return -E_NOENT;
    }
    switch (nodes[ino - 1].kind) {
    case DEV_TTY:
        return tty_write(buf, n);
    case DEV_GFX:
        return gfxdev_write(buf, n);
    case DEV_LED:
        v = parse_on_off(buf, n);
        if (v < 0) {
            return -E_INVAL;
        }
        if (v == 1) {
            led_on(nodes[ino - 1].arg);
        } else if (v == 0) {
            led_off(nodes[ino - 1].arg);
        }
        return (int)n;
    default:
        return (int)n;                  /* null: yutar */
    }
}

static int dev_readdir(uint32_t dir, uint32_t index, struct sys_dirent *ent)
{
    uint32_t k = 0;

    if (dir != DEVFS_ROOT) {
        return -E_NOTDIR;
    }
    if (index >= NODE_COUNT) {
        return -E_NOENT;
    }
    ent->type = FS_TYPE_DEV;
    while ((ent->name[k] = nodes[index].name[k]) != '\0') {
        k++;
    }
    return 0;
}

static int dev_stat(uint32_t ino, struct sys_stat *st)
{
    if (ino > NODE_COUNT) {
        return -E_NOENT;
    }
    st->type = (ino == DEVFS_ROOT) ? FS_TYPE_DIR : FS_TYPE_DEV;
    st->size = 0;
    return 0;
}

static int dev_poll(uint32_t ino, uint32_t timeout_ms)
{
    if (ino != DEVFS_ROOT && ino <= NODE_COUNT && nodes[ino - 1].kind == DEV_TTY) {
        return tty_poll(timeout_ms);
    }
    return 1;
}

static int dev_open(uint32_t ino, uint32_t task)
{
    if (ino != DEVFS_ROOT && ino <= NODE_COUNT && nodes[ino - 1].kind == DEV_GFX) {
        return gfxdev_open(task);
    }
    return 0;
}

static void dev_close(uint32_t ino, uint32_t task)
{
    if (ino != DEVFS_ROOT && ino <= NODE_COUNT && nodes[ino - 1].kind == DEV_GFX) {
        gfxdev_close(task);
    }
}

const vfs_ops_t devfs_ops = {
    .lookup = dev_lookup, .read = dev_read, .write = dev_write,
    .readdir = dev_readdir, .stat = dev_stat, .poll = dev_poll,
    .open = dev_open, .close = dev_close,
};
