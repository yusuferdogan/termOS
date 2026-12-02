/*
 * host_env.h — shell ve editor testlerinin ortak duzenegi (test_shell.c, test_edit.c)
 *
 * Uygulamalar yalnizca sistem cagrilarini kullandigi icin burada o cagrilar
 * gercek parcalarla saglanir:
 *
 *   sys_open / read / write ...  ->  vfs.c  ->  termfs.c (RAM goruntusu)
 *                                           ->  devfs.c  (gercek /dev; tty ve LED sahte)
 *                                           ->  sahte /proc (dort sabit dosya)
 *   /dev/tty'ye yazilan her sey  ->  console.c (gercek ANSI konsolu) -> 80x30 sahte ekran
 *   /dev/tty'den okuma           ->  testin verdigi tus dizisi; bitince "dosya sonu"
 *
 * Her test dosyasi bunu bir kez include eder (fonksiyonlar static).
 */
#ifndef HOST_ENV_H
#define HOST_ENV_H

#include <stdio.h>
#include <string.h>
#include "console.h"
#include "drivers.h"
#include "fs_dev.h"
#include "gfxdev.h"
#include "lineedit.h"
#include "shell.h"
#include "syscall.h"
#include "termfs.h"
#include "tty.h"
#include "vfs.h"

static int checks;
static int failures;

#define CHECK(cond) \
    do { checks++; if (!(cond)) { failures++; \
         printf("  FAIL %s:%d  %s\n", __FILE__, __LINE__, #cond); } } while (0)

#define T 0

/* tus kodlari (C dizgilerinde art arda yazilabilsin diye ayri parcalar) */
#define K_UP    "\x80"
#define K_DOWN  "\x81"
#define K_LEFT  "\x82"
#define K_RIGHT "\x83"
#define K_HOME  "\x84"
#define K_END   "\x85"
#define K_DEL   "\x86"
#define K_PGUP  "\x87"
#define K_PGDN  "\x88"
#define K_CTRLQ "\x11"
#define K_CTRLS "\x13"
#define K_ESC   "\x1b"
#define K_BS    "\x08"
#define K_CTRLC "\x03"
#define K_CTRLL "\x0c"
#define K_CTRLU "\x15"
#define K_WAIT  "\x1e"         /* tus degil: sys_poll bu noktada "sure doldu" der */

/* ---------------------------------------------------------------- sahte ekran */
static char scr[CON_ROWS][CON_COLS];
static int  cur_x, cur_y;
static int  n_bad;                      /* ekran disina yazma girisimi */
static console_t con;

static void scr_clear(uint8_t attr)
{
    (void)attr;
    memset(scr, ' ', sizeof scr);
}

static void scr_write(uint8_t x, uint8_t y, uint8_t attr, const char *buf, uint32_t len)
{
    (void)attr;
    if (y >= CON_ROWS || x + len > CON_COLS) {
        n_bad++;
        return;
    }
    memcpy(&scr[y][x], buf, len);
}

static int n_scroll;                    /* konsolun ekrani kaydirma sayisi */

static void scr_scroll(uint8_t n)
{
    n_scroll += n;
    for (; n > 0; n--) {
        memmove(scr[0], scr[1], (CON_ROWS - 1) * CON_COLS);
        memset(scr[CON_ROWS - 1], ' ', CON_COLS);
    }
}

static void scr_fill(uint8_t x, uint8_t y, uint8_t w, uint8_t h, uint8_t ch, uint8_t attr)
{
    (void)attr;
    for (uint8_t j = y; j < y + h && j < CON_ROWS; j++) {
        for (uint8_t i = x; i < x + w && i < CON_COLS; i++) {
            scr[j][i] = (char)ch;
        }
    }
}

static void scr_cursor(uint8_t x, uint8_t y, uint8_t mode)
{
    (void)mode;
    cur_x = x;
    cur_y = y;
}

static const con_ops_t scr_ops = { scr_write, scr_clear, scr_scroll, scr_fill, scr_cursor };

/* Imlecin bulundugu satir, sagdaki bosluklar atilmis. */
static const char *cur_row(void)
{
    static char row[CON_COLS + 1];
    int n = CON_COLS;

    memcpy(row, scr[cur_y], CON_COLS);
    while (n > 0 && row[n - 1] == ' ') {
        n--;
    }
    row[n] = '\0';
    return row;
}

/* ---------------------------------------------------------------- sahte tty ve LED */
static char     cap[1 << 16];           /* tty'ye yazilan her sey (ham) */
static uint32_t cap_len;
static const char *keys = "";
static uint32_t tty_mode = 99;
static uint32_t led_state[4];
static int      sync_result;
static int      n_sync;

int tty_write(const char *buf, uint32_t n)
{
    if (cap_len + n < sizeof cap) {
        memcpy(cap + cap_len, buf, n);
        cap_len += n;
        cap[cap_len] = '\0';
    }
    console_write(&con, buf, n);
    return (int)n;
}

static uint32_t host_ms;                /* sahte saat: sys_poll zaman asimlari ve os_sleep ilerletir */

/* ---- sahte grafik surucusu (drivers/gfx.S yerine) ----
 * gfx_send'e gelen her bayt gfx_log'a eklenir; her cagri bir "cerceve"dir.
 * Durum: SWAP iceren bir cerceveden sonra gfx_swap_polls sorgu boyunca
 * GFX_ST_SWAP doner (vsync bekleniyor); gfx_half_polls sorgu boyunca GFX_ST_HALF
 * (FIFO dolu); gfx_stuck != 0 ise hep mesgul (FPGA cevap vermiyor). */
static uint8_t  gfx_log[1 << 16];
static uint32_t gfx_len;
static uint32_t gfx_frames;             /* gfx_send cagri sayisi */
static uint32_t gfx_max_frame;          /* en uzun cerceve (bayt) */
static uint32_t gfx_swap_wait = 16;     /* her SWAP'tan sonra kac sorgu bekletilir */
static uint32_t gfx_swap_polls;
static uint32_t gfx_half_polls;
static uint32_t gfx_sent_while_half;    /* FIFO doluyken gonderilen cerceve (olmamali) */
static int      gfx_stuck;
static uint32_t gfx_polls;

uint8_t gfx_status(void)
{
    uint8_t st = 0;

    gfx_polls++;
    if (gfx_stuck) {
        return GFX_ST_BUSY | GFX_ST_SWAP | GFX_ST_HALF;
    }
    if (gfx_half_polls > 0) {
        gfx_half_polls--;
        st |= GFX_ST_HALF;
    }
    if (gfx_swap_polls > 0) {
        gfx_swap_polls--;
        st |= GFX_ST_SWAP | GFX_ST_BUSY;
    }
    return st;
}

void gfx_send(const uint8_t *buf, uint32_t len)
{
    uint32_t pos = 0;

    gfx_frames++;
    if (len > gfx_max_frame) {
        gfx_max_frame = len;
    }
    if (gfx_half_polls > 0) {
        gfx_sent_while_half++;
    }
    if (gfx_len + len <= sizeof gfx_log) {
        memcpy(gfx_log + gfx_len, buf, len);
        gfx_len += len;
    }
    while (pos < len) {                 /* cercevede SWAP var mi (komut komut yuru) */
        int l = gfx_packet_len(buf + pos, len - pos);

        if (l < 0) {
            break;
        }
        if (buf[pos] == GPU_OP_SWAP) {
            gfx_swap_polls = gfx_swap_wait;
        }
        pos += (uint32_t)l;
    }
}

void os_sleep(uint32_t ms)      { host_ms += ms; }

static void gfx_reset(void)
{
    gfx_len = 0;
    gfx_frames = 0;
    gfx_max_frame = 0;
    gfx_swap_wait = 16;
    gfx_swap_polls = 0;
    gfx_half_polls = 0;
    gfx_sent_while_half = 0;
    gfx_stuck = 0;
    gfx_polls = 0;
}
static int      n_reboot;
static int      n_panic;
static void   (*on_wait)(void);         /* her zaman asiminda cagrilir (test /proc icerigini degistirir) */

int tty_poll(uint32_t timeout_ms)
{
    if (*keys == K_WAIT[0]) {
        keys++;
        host_ms += timeout_ms;
        if (on_wait != 0) {
            on_wait();
        }
        return 0;
    }
    return 1;                           /* tus var ya da tuslar bitti (okuma "dosya sonu" verir) */
}

int tty_read(char *buf, uint32_t n)
{
    if (n == 0 || *keys == '\0') {
        return 0;                       /* tuslar bitti */
    }
    *buf = *keys++;
    return 1;
}

void led_on(uint32_t led)       { led_state[led] = 1; }
void led_off(uint32_t led)      { led_state[led] = 0; }
uint32_t led_get(uint32_t led)  { return led_state[led]; }

/* ---------------------------------------------------------------- sahte /proc */
static const char *const proc_name[] = { "tasks", "uptime", "meminfo", "fs" };
static const char *proc_text[] = { "GOREVLER\n", "SURE\n", "BELLEK\n", "DISK\n" };     /* testler degistirebilir */

static int pr_lookup(uint32_t dir, const char *name, uint32_t *ino)
{
    for (uint32_t i = 0; dir == 0 && i < 4; i++) {
        if (strcmp(name, proc_name[i]) == 0) {
            *ino = i + 1;
            return 0;
        }
    }
    return -E_NOENT;
}

static int pr_read(uint32_t ino, uint32_t off, void *buf, uint32_t n)
{
    return fs_read_slice(proc_text[ino - 1], (uint32_t)strlen(proc_text[ino - 1]), off, buf, n);
}

static int pr_readdir(uint32_t dir, uint32_t index, struct sys_dirent *ent)
{
    if (dir != 0 || index >= 4) {
        return -E_NOENT;
    }
    ent->type = FS_TYPE_FILE;
    strcpy(ent->name, proc_name[index]);
    return 0;
}

static int pr_stat(uint32_t ino, struct sys_stat *st)
{
    st->type = (uint8_t)(ino == 0 ? FS_TYPE_DIR : FS_TYPE_FILE);
    st->size = ino == 0 ? 0 : (uint32_t)strlen(proc_text[ino - 1]);
    return 0;
}

static const vfs_ops_t proc_ops = { .lookup = pr_lookup, .read = pr_read,
                                    .readdir = pr_readdir, .stat = pr_stat };

/* ---------------------------------------------------------------- sistem cagrilari */
int sys_open(const char *path, uint32_t flags)      { return vfs_open(T, path, flags); }
int sys_close(int fd)                               { return vfs_close(T, fd); }
int sys_read(int fd, void *buf, uint32_t n)         { return vfs_read(T, fd, buf, n); }
int sys_write(int fd, const void *buf, uint32_t n)  { return vfs_write(T, fd, buf, n); }
int sys_mkdir(const char *path)                     { return vfs_mkdir(T, path); }
int sys_unlink(const char *path)                    { return vfs_unlink(T, path); }
int sys_rename(const char *a, const char *b)        { return vfs_rename(T, a, b); }
int sys_stat(const char *path, struct sys_stat *st) { return vfs_stat(T, path, st); }
int sys_readdir(int fd, struct sys_dirent *ent)     { return vfs_readdir(T, fd, ent); }
int sys_chdir(const char *path)                     { return vfs_chdir(T, path); }
int sys_getcwd(char *buf, uint32_t n)               { return vfs_getcwd(T, buf, n); }
int sys_tty_mode(uint32_t mode)                     { tty_mode = mode; return 0; }
int sys_sync(void)                                  { n_sync++; return sync_result; }
int sys_poll(int fd, uint32_t timeout_ms)           { return vfs_poll(T, fd, timeout_ms); }
uint32_t sys_uptime_ms(void)                        { return host_ms; }
int sys_reboot(void)                                { n_reboot++; return 0; }      /* kartta donmez */
int sys_panic(void)                                 { n_panic++; return 0; }       /* kartta donmez */

/* ---------------------------------------------------------------- duzenek */
static _Alignas(8) uint8_t image[TFS_IMAGE_SIZE];

static void cap_reset(void)
{
    cap_len = 0;
    cap[0] = '\0';
}

static void boot(void)
{
    vfs_init();
    termfs_format(image);
    CHECK(termfs_mount(image) == 0);
    CHECK(termfs_make_defaults() == 0);
    CHECK(vfs_mount_root(&termfs_ops, TFS_ROOT_INO) == 0);
    CHECK(vfs_mount("/dev", &devfs_ops, DEVFS_ROOT) == 0);
    CHECK(vfs_mount("/proc", &proc_ops, 0) == 0);
    vfs_task_reset(T, CONSOLE_PATH);
    console_init(&con, &scr_ops);
    memset(led_state, 0, sizeof led_state);
    sync_result = 0;
    n_sync = 0;
    n_reboot = 0;
    n_panic = 0;
    host_ms = 0;
    on_wait = 0;
    proc_text[0] = "GOREVLER\n";
    gfx_reset();
    cap_reset();
}

/* Tek komut; ekrana yazilanlar cap'te. */
static int ex(const char *cmd)
{
    char line[256];

    cap_reset();
    strcpy(line, cmd);
    return shell_exec(line);
}

/* Bir oturum: acilis betigi + verilen tuslar; tuslar bitince shell doner. */
static void session(const char *k)
{
    cap_reset();
    console_init(&con, &scr_ops);       /* her oturum bos ekranla baslar */
    keys = k;
    shell_main();
}

static int says(const char *text)
{
    return strstr(cap, text) != 0;
}

/* Dosyanin icerigi tam olarak text mi */
static int file_is(const char *path, const char *text)
{
    char buf[512];
    int fd = vfs_open(T, path, O_RDONLY);
    int n;

    if (fd < 0) {
        return 0;
    }
    n = vfs_read(T, fd, buf, sizeof buf - 1);
    (void)vfs_close(T, fd);
    if (n < 0) {
        return 0;
    }
    buf[n] = '\0';
    if (strcmp(buf, text) != 0) {
        printf("    %s = \"%s\"\n", path, buf);
    }
    return strcmp(buf, text) == 0;
}

static int exists(const char *path)
{
    struct sys_stat st;

    return vfs_stat(T, path, &st) == 0;
}

static void put_file(const char *path, const char *text)
{
    int fd = vfs_open(T, path, O_WRONLY | O_CREAT | O_TRUNC);

    CHECK(fd >= 0);
    CHECK(vfs_write(T, fd, text, (uint32_t)strlen(text)) == (int)strlen(text));
    CHECK(vfs_close(T, fd) == 0);
}

#endif /* HOST_ENV_H */
