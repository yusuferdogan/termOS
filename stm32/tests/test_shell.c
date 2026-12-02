/*
 * test_shell.c — shell'in (apps/shell.c) ve satir duzenleyicinin (apps/lineedit.c)
 * PC testleri
 *
 * Shell yalnizca sistem cagrilarini kullandigi icin burada o cagrilar gercek
 * parcalarla saglanir:
 *
 *   sys_open / read / write ...  ->  vfs.c  ->  termfs.c (RAM goruntusu)
 *                                           ->  devfs.c  (gercek /dev; tty ve LED sahte)
 *                                           ->  sahte /proc (dort sabit dosya)
 *   /dev/tty'ye yazilan her sey  ->  console.c (gercek ANSI konsolu) -> 80x30 sahte ekran
 *   /dev/tty'den okuma           ->  testin verdigi tus dizisi; bitince "dosya sonu"
 *
 * Boylece hem komutlarin dosya sistemindeki etkisi hem de ekranda gorunen satir
 * (imlec yeri dahil) denetlenir.
 *
 * Calistirma: stm32 klasorunde "make test".
 */
#include <stdio.h>
#include <string.h>
#include "console.h"
#include "drivers.h"
#include "fs_dev.h"
#include "lineedit.h"
#include "shell.h"
#include "syscall.h"
#include "termfs.h"
#include "tty.h"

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
#define K_BS    "\x08"
#define K_CTRLC "\x03"
#define K_CTRLL "\x0c"
#define K_CTRLU "\x15"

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

static void scr_scroll(uint8_t n)
{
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
static const char *const proc_text[] = { "GOREVLER\n", "SURE\n", "BELLEK\n", "DISK\n" };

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

/* ---------------------------------------------------------------- testler */

static void test_parse(void)
{
    printf("ayristirma ve yonlendirme\n");
    boot();
    CHECK(ex("echo merhaba dunya") == 0 && strcmp(cap, "merhaba dunya\n") == 0);
    CHECK(ex("   echo    a   b  ") == 0 && strcmp(cap, "a b\n") == 0);     /* fazla bosluk */
    CHECK(ex("echo\ta") == 0 && strcmp(cap, "a\n") == 0);
    CHECK(ex("echo") == 0 && strcmp(cap, "\n") == 0);
    CHECK(ex("") == 0 && cap_len == 0);
    CHECK(ex("    ") == 0 && cap_len == 0);
    CHECK(ex("# yalnizca yorum") == 0 && cap_len == 0);
    CHECK(ex("echo a # yorum > /x") == 0 && strcmp(cap, "a\n") == 0 && !exists("/x"));
    CHECK(ex("echo a#b") == 0 && strcmp(cap, "a#b\n") == 0);              /* sozcuk ici '#' yorum degil */

    /* tirnak */
    CHECK(ex("echo \"a   b\" c") == 0 && strcmp(cap, "a   b c\n") == 0);
    CHECK(ex("echo \"a > b # c\"") == 0 && strcmp(cap, "a > b # c\n") == 0 && !exists("/b"));
    CHECK(ex("echo x\"y z\"w") == 0 && strcmp(cap, "xy zw\n") == 0);
    CHECK(ex("echo \"\" son") == 0 && strcmp(cap, " son\n") == 0);         /* bos sozcuk */
    CHECK(ex("echo \"acik") == -E_INVAL && says("tirnak"));

    /* yonlendirme */
    CHECK(ex("echo bir > /a.txt") == 0 && cap_len == 0 && file_is("/a.txt", "bir\n"));
    CHECK(ex("echo iki >> /a.txt") == 0 && file_is("/a.txt", "bir\niki\n"));
    CHECK(ex("echo uc>/a.txt") == 0 && file_is("/a.txt", "uc\n"));         /* bitisik, uzerine yazar */
    CHECK(ex("echo dort>>/a.txt") == 0 && file_is("/a.txt", "uc\ndort\n"));
    CHECK(ex("echo > /a.txt bes") == 0 && file_is("/a.txt", "bes\n"));     /* hedef ortada */
    CHECK(ex("echo x > \"/bos luk.txt\"") == 0 && file_is("/bos luk.txt", "x\n"));
    CHECK(ex("> /yeni.txt") == 0 && file_is("/yeni.txt", ""));             /* yalnizca olusturur */
    CHECK(ex("echo x >") == -E_INVAL && says("dosya adi yok"));
    CHECK(ex("echo x > /a > /b") == -E_INVAL && says("birden fazla"));
    CHECK(ex("echo x > > /b") == -E_INVAL);
    CHECK(file_is("/a.txt", "bes\n"));                                     /* hatali satir dokunmadi */
    CHECK(ex("echo x > /yok/a") == -E_NOENT && says("/yok/a"));
    CHECK(ex("echo x > /proc/yeni") == -E_ROFS);
    CHECK(ex("echo x > /home") == -E_ISDIR);
    CHECK(ex("echo yan > /dev/null") == 0 && cap_len == 0);

    /* komut bulma ve arguman sayisi */
    CHECK(ex("yokboyle a b") == -E_NOENT && says("boyle bir komut yok"));
    CHECK(ex("yokboyle > /olusmasin") == -E_NOENT && !exists("/olusmasin"));
    CHECK(ex("mv tek") == -E_INVAL && says("kullanim: mv eski yeni"));
    CHECK(ex("pwd fazla") == -E_INVAL && says("kullanim: pwd"));
    CHECK(ex("cat") == -E_INVAL);
    CHECK(ex("cat > /olusmasin2") == -E_INVAL && !exists("/olusmasin2"));  /* kullanim hatasi dosya acmaz */
    CHECK(ex("echo 1 2 3 4 5 6 7") == 0 && strcmp(cap, "1 2 3 4 5 6 7\n") == 0);
    CHECK(ex("echo 1 2 3 4 5 6 7 8") == -E_INVAL && says("cok fazla sozcuk"));
    CHECK(termfs_check() == 0);
}

static void test_files(void)
{
    printf("dosya komutlari\n");
    boot();
    CHECK(ex("pwd") == 0 && strcmp(cap, "/\n") == 0);
    CHECK(ex("cd") == 0 && ex("pwd") == 0 && strcmp(cap, "/home\n") == 0);         /* bos cd: /home */
    CHECK(ex("cd ..") == 0 && ex("pwd") == 0 && strcmp(cap, "/\n") == 0);
    CHECK(ex("cd /yok") == -E_NOENT && says("/yok: boyle bir dosya"));
    CHECK(ex("cd /etc/rc") == -E_NOTDIR);
    CHECK(ex("cd /home") == 0);

    CHECK(ex("mkdir a b c") == 0 && exists("/home/a") && exists("/home/b") && exists("/home/c"));
    CHECK(ex("mkdir d a e") == -E_EXIST && says("a: zaten var"));          /* hata digerlerini durdurmaz */
    CHECK(exists("/home/d") && exists("/home/e"));
    CHECK(ex("touch a/x.txt y.txt") == 0 && file_is("/home/a/x.txt", "") && file_is("/home/y.txt", ""));
    CHECK(ex("echo dolu > y.txt") == 0 && ex("touch y.txt") == 0 && file_is("/home/y.txt", "dolu\n"));
    CHECK(ex("rm a") == -E_NOTEMPTY && says("klasor bos degil"));
    CHECK(ex("rm a/x.txt a b") == 0 && !exists("/home/a") && !exists("/home/b"));
    CHECK(ex("rm yok c") == -E_NOENT && !exists("/home/c"));
    CHECK(ex("mv y.txt z.txt") == 0 && !exists("/home/y.txt") && file_is("/home/z.txt", "dolu\n"));
    CHECK(ex("mv z.txt d") == -E_EXIST && says("d: zaten var"));
    CHECK(ex("mv yok q") == -E_NOENT && says("yok: boyle"));
    CHECK(ex("mv z.txt /proc/z") == -E_XDEV);

    /* cat */
    CHECK(ex("cat z.txt") == 0 && strcmp(cap, "dolu\n") == 0);
    CHECK(ex("echo ikinci > w.txt") == 0);
    CHECK(ex("cat z.txt w.txt") == 0 && strcmp(cap, "dolu\nikinci\n") == 0);
    CHECK(ex("cat z.txt yok w.txt") == -E_NOENT && says("dolu\n") && says("ikinci\n") && says("yok: boyle"));
    CHECK(ex("cat /home") == -E_ISDIR && says("bu bir klasor"));
    CHECK(ex("cat /dev/tty") == -E_INVAL && says("atlandi"));
    CHECK(ex("cat /dev/null") == 0 && cap_len == 0);
    CHECK(ex("cat z.txt w.txt > /home/birlesik") == 0 && cap_len == 0);
    CHECK(file_is("/home/birlesik", "dolu\nikinci\n"));
    CHECK(ex("cat /home/readme.txt > /home/kopya") == 0);
    CHECK(ex("cat kopya") == 0 && says("TermFS") && cap_len > 150);        /* 128 baytlik parcadan uzun */

    /* ls */
    CHECK(ex("ls") == 0);
    CHECK(says("readme.txt\n") || says("readme.txt\x1b"));
    CHECK(says("d/") && says("z.txt") && !says(".."));
    CHECK(ex("ls /") == 0 && says("home/") && says("dev/") && says("\x1b[36m"));   /* klasorler renkli */
    CHECK(ex("ls /dev") == 0 && says("led_green") && says("\x1b[33m"));
    CHECK(ex("ls -l") == 0 && says("-      5  z.txt") && says("d      -  "));
    CHECK(ex("ls -l /home/z.txt") == 0 && strcmp(cap, "/home/z.txt  5 bayt\n") == 0);
    CHECK(ex("ls z.txt") == 0 && strcmp(cap, "z.txt\n") == 0);
    CHECK(ex("ls /yok") == -E_NOENT);
    CHECK(ex("ls / > /home/liste") == 0 && cap_len == 0);
    CHECK(ex("cat liste") == 0 && says("home/\n") && !says("\x1b"));        /* dosyada renk kodu yok */
    CHECK(ex("ls -l /dev > liste") == 0 && ex("cat liste") == 0 && says("c      -  tty\n"));

    /* /proc kisayollari */
    CHECK(ex("df") == 0 && strcmp(cap, "DISK\n") == 0);
    CHECK(ex("ps") == 0 && strcmp(cap, "GOREVLER\n") == 0);
    CHECK(ex("free") == 0 && strcmp(cap, "BELLEK\n") == 0);
    CHECK(ex("uptime") == 0 && strcmp(cap, "SURE\n") == 0);
    CHECK(ex("ps > gorevler") == 0 && file_is("/home/gorevler", "GOREVLER\n"));
    CHECK(termfs_check() == 0);
}

static void test_disk_full(void)
{
    char cmd[64];
    int i;

    printf("dolu disk\n");
    boot();
    CHECK(ex("cd /home") == 0);
    CHECK(ex("cat readme.txt > b0") == 0);
    for (i = 1; i < 400; i++) {                         /* disk dolana kadar buyut */
        snprintf(cmd, sizeof cmd, "cat readme.txt >> b%d", i / 30);
        if (ex(cmd) < 0) {
            break;
        }
    }
    CHECK(i < 400);
    CHECK(says("diskte yer kalmadi") || says("dosya cok buyuk"));
    for (i = 0; i < 200 && !says("diskte yer kalmadi"); i++) {
        snprintf(cmd, sizeof cmd, "cat readme.txt >> c%d", i / 30);
        (void)ex(cmd);
    }
    CHECK(says("diskte yer kalmadi"));
    CHECK(ex("echo sigmaz > yeni") < 0);
    CHECK(termfs_check() == 0);
    CHECK(ex("rm b0") == 0 && ex("echo sigar > yeni") == 0 && file_is("/home/yeni", "sigar\n"));
    CHECK(termfs_check() == 0);

    /* Yazma sirasinda dolan disk: dosya acilir ama yazilamaz. Once disk tam doldurulur. */
    boot();
    {
        static char block[512];
        char name[32];
        int n_small = 0;
        int fd;

        memset(block, 'k', sizeof block);
        put_file("/var", "12345");                      /* 5 bayt: bir blok tutar */
        put_file("/kaynak", "");
        fd = vfs_open(T, "/kaynak", O_WRONLY);
        CHECK(vfs_write(T, fd, block, 512) == 512 && vfs_close(T, fd) == 0);
        for (int i = 0; i < 6; i++) {                   /* 6 x 12 blok */
            snprintf(name, sizeof name, "/buyuk%d", i);
            fd = vfs_open(T, name, O_WRONLY | O_CREAT);
            for (int j = 0; j < 12; j++) {
                CHECK(vfs_write(T, fd, block, 512) == 512);
            }
            CHECK(vfs_close(T, fd) == 0);
        }
        for (;;) {                                      /* kalan bloklar birer birer */
            snprintf(name, sizeof name, "/kucuk%d", n_small);
            fd = vfs_open(T, name, O_WRONLY | O_CREAT);
            CHECK(fd >= 0);
            if (vfs_write(T, fd, block, 512) != 512) {
                (void)vfs_close(T, fd);
                break;
            }
            (void)vfs_close(T, fd);
            n_small++;
        }
        CHECK(n_small >= 2);
        /* hic bos blok yok: var olan bos dosyaya yonlendirme acilir ama yazamaz */

        snprintf(name, sizeof name, "/kucuk%d", n_small);
        {
            char cmd[48];

            snprintf(cmd, sizeof cmd, "echo sigmaz > %s", name);       /* bos kalan son dosya */
            CHECK(ex(cmd) == -E_NOSPC && says("diskte yer kalmadi") && says(name));
            CHECK(file_is(name, ""));
        }
        /* bos blok yok: 5 baytlik dosyaya 512 bayt eklenince SON parca yarim yazilir */
        CHECK(ex("cat /kaynak >> /var") == -E_NOSPC && says("/var: diskte yer kalmadi"));
        CHECK(ex("ls -l /var") == 0 && says("512 bayt"));      /* blogun sonuna kadar yazildi */
        CHECK(termfs_check() == 0);
    }
}

static void test_misc(void)
{
    printf("led, color, sync, help\n");
    boot();
    CHECK(ex("led yesil on") == 0 && led_state[LED_GREEN] == 1 && cap_len == 0);
    CHECK(ex("led blue on") == 0 && led_state[LED_BLUE] == 1);
    CHECK(ex("led yesil off") == 0 && led_state[LED_GREEN] == 0 && led_state[LED_BLUE] == 1);
    CHECK(ex("led") == 0 && says("yesil: off\n") && says("mavi: on\n") && says("turuncu: off\n")
          && says("kirmizi: off\n"));
    CHECK(ex("led pembe on") == -E_INVAL && says("boyle bir LED yok"));
    CHECK(ex("led yesil") == -E_INVAL && ex("led yesil belki") == -E_INVAL && says("kullanim"));
    CHECK(led_state[LED_GREEN] == 0);

    CHECK(ex("color") == 0 && says("kirmizi") && says("\x1b[31m") && !says("siyah"));
    CHECK(ex("color yesil") == 0 && says("\x1b[32m"));
    CHECK(ex("ls /") == 0 && says("\x1b[0m\x1b[32m"));          /* sifirlamadan sonra secilen renge doner */
    CHECK(ex("yokboyle") < 0 && says("\x1b[0m\x1b[32m"));       /* hata iletisinden sonra da */
    CHECK(ex("ls / > /l") == 0 && ex("cat /l") == 0 && !says("\x1b"));
    CHECK(ex("color siyah") == -E_INVAL && ex("color pembe") == -E_INVAL);
    CHECK(ex("color beyaz") == 0 && ex("ls /") == 0 && !says("\x1b[0m\x1b[3"));

    sync_result = 0;
    n_sync = 0;
    CHECK(ex("sync") == 0 && says("flash'a kaydedildi") && n_sync == 1);
    sync_result = 1;
    CHECK(ex("sync") == 0 && says("degisiklik yok"));
    sync_result = -E_IO;
    CHECK(ex("sync") == -E_IO && says("flash'a yazilamadi"));

    CHECK(ex("help") == 0);
    CHECK(says("ls") && says("mkdir") && says("sync") && says("cube") && says("Yonlendirme"));
    CHECK(ex("help mv") == 0 && says("eski yeni") && !says("mkdir"));
    CHECK(ex("help yok") == -E_NOENT);
    CHECK(ex("help > /h.txt") == 0 && ex("cat /h.txt") == 0 && says("reboot") && !says("\x1b"));
    CHECK(ex("edit a.txt") == -E_NOSYS && says("henuz yazilmadi"));
    CHECK(ex("cube -w") == -E_NOSYS && ex("reboot") == -E_NOSYS && ex("top") == -E_NOSYS);
    CHECK(ex("clear") == 0 && strcmp(cap, "\x1b[2J\x1b[H") == 0);
    CHECK(ex("clear > /c") == 0 && file_is("/c", ""));
}

static void test_scripts(void)
{
    char big[400];

    printf("betikler\n");
    boot();
    put_file("/a.sh", "# yorum\n\necho bir\n   \nmkdir /sd\r\necho iki > /sd/f\necho son");   /* son satirda \n yok */
    CHECK(ex("sh /a.sh") == 0 && strcmp(cap, "bir\nson\n") == 0);
    CHECK(file_is("/sd/f", "iki\n"));

    /* hatali satir: yer bildirilir, betik surer */
    put_file("/b.sh", "echo once\nyokboyle\ncat /yok\necho sonra\n");
    CHECK(ex("sh /b.sh") == 0);
    CHECK(says("once\n") && says("sonra\n"));
    CHECK(says("/b.sh:2: yokboyle: boyle bir komut yok") && says("/b.sh:3: /yok: boyle bir dosya"));

    /* ic ice ve derinlik siniri */
    put_file("/c1.sh", "echo c1\nsh /c2.sh\necho c1 bitti\n");
    put_file("/c2.sh", "echo c2\nsh /c3.sh\necho c2 bitti\n");
    put_file("/c3.sh", "echo c3\nsh /c4.sh\necho c3 bitti\n");
    put_file("/c4.sh", "echo c4 OLMAMALI\n");
    CHECK(ex("sh /c1.sh") == 0);
    CHECK(says("c1\nc2\nc3\n") && says("c3 bitti\nc2 bitti\nc1 bitti\n") && !says("OLMAMALI"));
    CHECK(says("/c3.sh:2: /c4.sh: betikler cok derin"));
    put_file("/kendi.sh", "echo tur\nsh /kendi.sh\n");                      /* sonsuz ozyineleme durur */
    CHECK(ex("sh /kendi.sh") == 0 && says("cok derin"));
    CHECK(ex("echo sag") == 0 && strcmp(cap, "sag\n") == 0);                /* hata iletisinde betik adi kalmadi */
    CHECK(ex("yokboyle") < 0 && !says(".sh:"));

    /* yonlendirme betigin butun ciktisini alir; icerideki yonlendirme kendi dosyasina gider */
    put_file("/d.sh", "echo d1\necho ic > /ic.txt\necho d2\nls /proc\n");
    CHECK(ex("sh /d.sh > /dis.txt") == 0 && cap_len == 0);
    CHECK(file_is("/dis.txt", "d1\nd2\ntasks\nuptime\nmeminfo\nfs\n") && file_is("/ic.txt", "ic\n"));

    /* cok uzun satir atlanir, sonrakiler calisir */
    memset(big, 'x', sizeof big);
    memcpy(big, "echo ", 5);
    strcpy(big + 300, "\necho kisa\n");
    put_file("/uzun.sh", big);
    CHECK(ex("sh /uzun.sh") == 0 && says("/uzun.sh:1: satir: cok uzun") && says("kisa\n") && !says("xxxx"));
    memset(big, 'y', 127);                                                  /* tam 127 karakter: sigar */
    memcpy(big, "echo ", 5);
    strcpy(big + 127, "\n");
    put_file("/tam.sh", big);
    CHECK(ex("sh /tam.sh") == 0 && cap_len == 123 && !says("cok uzun"));

    CHECK(ex("sh /yok.sh") == -E_NOENT);
    CHECK(ex("sh /home") == -E_INVAL && says("dosya degil"));
    CHECK(ex("sh /dev/null") == -E_INVAL);
    CHECK(ex("sh") == -E_INVAL && says("kullanim: sh dosya"));
    put_file("/bos.sh", "");
    CHECK(ex("sh /bos.sh") == 0 && cap_len == 0);

    /* acik dosya sizmasi yok: betiklerden sonra 5 dosya daha acilabilir (8 - 3) */
    {
        int fds[5];

        for (int i = 0; i < 5; i++) {
            fds[i] = vfs_open(T, "/a.sh", O_RDONLY);
            CHECK(fds[i] >= 0);
        }
        CHECK(vfs_open(T, "/a.sh", O_RDONLY) == -E_MFILE);
        for (int i = 0; i < 5; i++) {
            CHECK(vfs_close(T, fds[i]) == 0);
        }
    }
    CHECK(termfs_check() == 0);
}

static void test_session(void)
{
    printf("oturum: acilis betigi, istem\n");
    boot();
    put_file("/etc/rc", "echo RC CALISTI\nmkdir /home/rcden\n");
    session("");
    CHECK(says("TermOS shell") && says("RC CALISTI\n") && exists("/home/rcden"));
    CHECK(tty_mode == TTY_MODE_RAW);
    CHECK(strcmp(cur_row(), "termos:/home$") == 0 && cur_x == 14);          /* /home'da baslar */

    session("pwd\necho a > f.txt\ncd /etc\npwd\n");
    CHECK(says("/home\n") && says("/etc\n") && file_is("/home/f.txt", "a\n"));
    CHECK(strcmp(cur_row(), "termos:/etc$") == 0 && cur_x == 13);
    CHECK(sh_lines >= 4 && sh_cmds_done >= 4 && sh_last_len == 3 && memcmp((const void *)sh_last, "pwd", 4) == 0);

    /* rc yoksa sessizce gecilir; /home yoksa kokte kalinir */
    CHECK(ex("cd /") == 0 && ex("rm /etc/rc /home/f.txt /home/rcden /home/readme.txt /home") == 0);
    session("pwd\n");
    CHECK(!says("boyle bir dosya") && says("/\n"));
    CHECK(strcmp(cur_row(), "termos:/$") == 0);

    /* uzun yol istemde kisalir */
    CHECK(ex("mkdir /cokuzunbirklasoradi111") == 0 && ex("mkdir /cokuzunbirklasoradi111/cokuzunbirklasoradi222") == 0);
    session("cd /cokuzunbirklasoradi111/cokuzunbirklasoradi222\nx");
    CHECK(strncmp(cur_row(), "termos:...", 10) == 0 && strlen(cur_row()) == 7 + 40 + 2 + 1);
    CHECK(strcmp(cur_row() + 7 + 40 - 5, "di222$ x") == 0);
    CHECK(n_bad == 0);
}

static void test_editor(void)
{
    char longline[200];
    int row;

    printf("satir duzenleyici (ekranda)\n");
    boot();
    CHECK(ex("rm /etc/rc") == 0);
#define P "termos:/home$ "
    session("echo abc");
    CHECK(strcmp(cur_row(), P "echo abc") == 0 && cur_x == 14 + 8);
    session("echo abc" K_LEFT K_LEFT "X");                      /* ortaya ekleme */
    CHECK(strcmp(cur_row(), P "echo aXbc") == 0 && cur_x == 14 + 7);
    session("echo abc" K_LEFT K_BS);
    CHECK(strcmp(cur_row(), P "echo ac") == 0 && cur_x == 14 + 6);
    session("echo abc" K_HOME K_DEL K_DEL);
    CHECK(strcmp(cur_row(), P "ho abc") == 0 && cur_x == 14);
    session("abc" K_HOME K_BS K_LEFT "1" K_END "2" K_RIGHT K_DEL "3");      /* sinirlarda tuslar etkisiz */
    CHECK(strcmp(cur_row(), P "1abc23") == 0 && cur_x == 14 + 6);
    session("abc" "\x01" "1" "\x05" "2");                       /* Ctrl+A / Ctrl+E */
    CHECK(strcmp(cur_row(), P "1abc2") == 0);
    session("silinecek" K_CTRLU "yeni");
    CHECK(strcmp(cur_row(), P "yeni") == 0);
    session("a\tb\x1b" "c\x7f\x88");                            /* bilinmeyen tuslar yok sayilir */
    CHECK(strcmp(cur_row(), P "abc") == 0);

    /* Ctrl+C satiri atar, calistirmaz */
    session("mkdir /home/olmasin" K_CTRLC "echo sonraki\n");
    CHECK(!exists("/home/olmasin") && says("^C\n") && says("sonraki\n"));
    /* Ctrl+L: ekran temizlenir, istem ve yarim satir en uste gelir */
    session("echo bir\necho yar" K_LEFT K_CTRLL);
    CHECK(cur_y == 0 && strcmp(cur_row(), P "echo yar") == 0 && cur_x == 14 + 7);
    CHECK(scr[1][0] == ' ' && scr[2][0] == ' ');
    session("echo yar" K_CTRLL "im\n");
    CHECK(says("yarim\n"));

    /* duzenlenen satir komuta dogru gider */
    session("echo abc" K_LEFT K_LEFT "X" K_HOME K_DEL "E" K_END " > /home/e.txt\n");
    CHECK(says("Echo: boyle bir komut yok") && !exists("/home/e.txt"));

    /* gecmis */
    session("echo 1\necho 2\necho 3\n" K_UP);
    CHECK(strcmp(cur_row(), P "echo 3") == 0 && cur_x == 14 + 6);
    session("echo 1\necho 2\necho 3\n" K_UP K_UP K_UP K_UP K_UP);          /* en eskide durur */
    CHECK(strcmp(cur_row(), P "echo 1") == 0);
    session("echo 1\necho 2\necho 3\n" K_UP K_UP K_DOWN);
    CHECK(strcmp(cur_row(), P "echo 3") == 0);
    session("echo 1\necho 2\nyarim" K_UP K_UP K_DOWN K_DOWN K_DOWN);        /* yarim satir geri gelir */
    CHECK(strcmp(cur_row(), P "yarim") == 0);
    session("echo 1\n" K_DOWN "x");
    CHECK(strcmp(cur_row(), P "x") == 0);
    session("echo 1\necho 2\necho 2\necho 2\n" K_UP K_UP);                  /* tekrarlar tek girdi */
    CHECK(strcmp(cur_row(), P "echo 1") == 0);
    session("echo 1\n\n\n" K_UP);                                             /* bos satir saklanmaz */
    CHECK(strcmp(cur_row(), P "echo 1") == 0);
    session("echo 1\n" K_CTRLC K_UP);
    CHECK(strcmp(cur_row(), P "echo 1") == 0);
    session("echo gecmis > /home/g.txt\necho baska\n" K_UP K_UP K_LEFT K_LEFT K_LEFT K_LEFT K_BS "G\n");
    CHECK(file_is("/home/G.txt", "gecmis\n"));                              /* gecmisten alinan duzenlenip calisir */
    session("echo 0\necho 1\necho 2\necho 3\necho 4\necho 5\necho 6\necho 7\necho 8\n"
            K_UP K_UP K_UP K_UP K_UP K_UP K_UP K_UP K_UP K_UP K_UP);        /* 8 komut tutulur */
    CHECK(strcmp(cur_row(), P "echo 1") == 0);

    /* uzun satir: tek ekran satirinda kayar, son sutuna yazilmaz, alt satira tasmaz */
    memset(longline, 0, sizeof longline);
    strcpy(longline, "echo ");
    for (int i = 5; i < 100; i++) {
        longline[i] = (char)('a' + i % 26);
    }
    session(longline);
    row = cur_y;
    CHECK(cur_x == 79 && scr[row][79] == ' ' && scr[row][14] == '<' && scr[row][78] == longline[99]);
    CHECK(scr[row + 1][0] == ' ' && n_bad == 0);
    strcat(longline, K_HOME);
    session(longline);
    CHECK(cur_y == row && cur_x == 14 && scr[row][14] == 'e' && scr[row][78] == '>' && scr[row][79] == ' ');
    longline[100] = '\0';
    strcat(longline, K_HOME K_END K_LEFT K_LEFT);
    session(longline);
    CHECK(cur_x == 77 && scr[row][14] == '<' && scr[row][78] == longline[99]);
    longline[100] = '\0';
    strcat(longline, " > /home/uzun.txt\n");
    session(longline);
    longline[100] = '\0';
    strcat(longline, "\n");
    CHECK(file_is("/home/uzun.txt", longline + 5));

    /* 127 karakter siniri: fazlasi alinmaz */
    memset(longline, 'z', sizeof longline);
    memcpy(longline, "echo ", 5);
    longline[150] = '\n';
    longline[151] = '\0';
    session(longline);
    CHECK(strstr(cap, "\nzzzz") != 0 || says("zzzz"));
    {
        const char *z = strstr(cap, "\n");      /* yanki satirindan sonraki cikti */
        uint32_t count = 0;

        z = strrchr(cap, 'z');
        while (z >= cap && *z == 'z') {
            count++;
            z--;
        }
        CHECK(count == 122);                    /* 127 - "echo " */
    }
    CHECK(n_bad == 0 && termfs_check() == 0);
#undef P
}

int main(void)
{
    setvbuf(stdout, 0, _IONBF, 0);
    test_parse();
    test_files();
    test_disk_full();
    test_misc();
    test_scripts();
    test_session();
    test_editor();
    printf("%d kontrol, %d hata\n%s: test_shell\n", checks, failures, failures == 0 ? "PASS" : "FAIL");
    return failures == 0 ? 0 : 1;
}
