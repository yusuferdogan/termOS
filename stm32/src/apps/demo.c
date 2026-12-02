/*
 * demo.c — Asama 7-10 demosu: AYRICALIKSIZ bir uygulama, gecici komut satiri
 *
 * Bu dosya cekirdegin ya da suruculerin hicbir fonksiyonunu cagirmaz; yalnizca
 * sistem cagrilarini (syscall.h) kullanir. Ekran ve klavye de birer dosyadir
 * (fd 1 ve fd 0, ikisi de /dev/tty).
 *
 * Komutlar (Asama 8'in gecici test komutlari; asil shell Asama 11'de):
 *   ls [yol]            klasoru listeler
 *   cat yol             dosyayi ekrana basar
 *   echo yazi           yaziyi ekrana basar
 *   echo yazi > yol     yaziyi dosyaya yazar, yoksa olusturur (>> sona ekler)
 *   mkdir yol, rm yol   klasor olustur / dosya ya da bos klasor sil
 *   mv eski yeni        tasi / yeniden adlandir
 *   touch yol           bos dosya olustur
 *   cd [yol], pwd       calisma dizini
 *   sync                dosya sistemini flash'a kaydeder (30 sn sonra kendiliginden de olur)
 *   temizle, sure, ham  (Asama 7'den)
 */
#include <stdint.h>
#include "fmt.h"
#include "syscall.h"

#define LINE_MAX    128
#define ESC         "\x1b"

/* ST-LINK ile okunabilen sayaclar */
volatile uint32_t demo_control;         /* gorevin okudugu CONTROL degeri */
volatile uint32_t demo_lines;           /* okunan satir sayisi */
volatile uint32_t demo_last_len;        /* son satirin boyu ('\n' haric) */
volatile uint8_t  demo_last[16];        /* son satirin basi */
volatile uint32_t demo_cmds_done;       /* islenmesi biten komut sayisi */

static uint32_t str_len(const char *s)
{
    uint32_t n = 0;

    while (s[n] != '\0') {
        n++;
    }
    return n;
}

static int str_eq(const char *a, const char *b)
{
    while (*a != '\0' && *a == *b) {
        a++;
        b++;
    }
    return *a == *b;
}

static void out(const char *s)
{
    (void)sys_write(1, s, str_len(s));
}

static void out_u32(uint32_t v)
{
    char num[12];

    (void)fmt_u32(v, num);
    out(num);
}

static void cmd_cat(const char *path);

static void banner(void)
{
    uint32_t control;

    __asm__ volatile ("mrs %0, control" : "=r" (control));
    demo_control = control;

    out("\n" ESC "[44;37m TermOS - Asama 10: kalici dosya sistemi (flash) " ESC "[0m\n\n");
    out("Bu yaziyi ayricaliksiz bir gorev sys_write ile basiyor.\n");
    out("  gorev no (sys_getpid) : ");
    out_u32((uint32_t)sys_getpid());
    out("\n  CONTROL yazmaci       : ");
    out_u32(control);
    out((control & 1u) ? "  " ESC "[32m(bit 0 = 1: ayricaliksiz)" ESC "[0m\n"
                       : "  " ESC "[41;37m(bit 0 = 0: AYRICALIKLI, hata!)" ESC "[0m\n");
    out("  renkler               : "
        ESC "[31mkirmizi " ESC "[32myesil " ESC "[33msari " ESC "[34mmavi "
        ESC "[35mmor " ESC "[36mcamgobegi " ESC "[37mbeyaz" ESC "[0m\n");
    out("  arka planlar          : "
        ESC "[41m    " ESC "[42m    " ESC "[43m    " ESC "[44m    "
        ESC "[45m    " ESC "[46m    " ESC "[47m    " ESC "[0m\n\n");
    cmd_cat("/etc/motd");
    out("\nKomutlar: " ESC "[33mls cat echo mkdir rm mv touch cd pwd sync temizle sure ham" ESC "[0m\n");
    out("Dene    : cd /home   echo merhaba > a.txt   cat a.txt   ls   cat /proc/fs\n");
}

/* Ham kip: her tus aninda gelir, yanki yok. q ile cikilir. */
static void raw_demo(void)
{
    static const char digits[] = "0123456789ABCDEF";
    char hex[3];
    char key;

    out("Ham kip: basilan her tusun kodu yazilir. Cikis: q\n");
    (void)sys_tty_mode(TTY_MODE_RAW);
    for (;;) {
        if (sys_read(0, &key, 1) != 1) {
            continue;
        }
        if (key == 'q') {
            break;
        }
        hex[0] = digits[((uint8_t)key) >> 4];
        hex[1] = digits[((uint8_t)key) & 0x0Fu];
        hex[2] = '\0';
        out(ESC "[36m0x");
        out(hex);
        out(ESC "[0m ");
    }
    (void)sys_tty_mode(TTY_MODE_CANON);
    out("\nKanonik kipe donuldu.\n");
}

static void out_error(const char *what, int err)
{
    const char *msg;

    switch (-err) {
    case E_NOENT:       msg = "boyle bir dosya ya da klasor yok"; break;
    case E_NOTDIR:      msg = "klasor degil"; break;
    case E_ISDIR:       msg = "bu bir klasor"; break;
    case E_ROFS:        msg = "salt okunur dosya sistemi"; break;
    case E_INVAL:       msg = "gecersiz arguman"; break;
    case E_MFILE:       msg = "cok fazla acik dosya"; break;
    case E_NAMETOOLONG: msg = "ad cok uzun"; break;
    case E_NOMEM:       msg = "bellek kalmadi"; break;
    case E_ACCES:       msg = "bu dosyada yapilamaz"; break;
    case E_EXIST:       msg = "zaten var"; break;
    case E_NOTEMPTY:    msg = "klasor bos degil"; break;
    case E_NOSPC:       msg = "diskte yer kalmadi"; break;
    case E_FBIG:        msg = "dosya cok buyuk (en fazla 6144 bayt)"; break;
    case E_BUSY:        msg = "kullanimda"; break;
    case E_XDEV:        msg = "baska bir dosya sistemine tasinamaz"; break;
    case E_IO:          msg = "flash'a yazilamadi"; break;
    default:            msg = "hata"; break;
    }
    out(ESC "[31m");
    out(what);
    out(": ");
    out(msg);
    out(" (-");
    out_u32((uint32_t)-err);
    out(")" ESC "[0m\n");
}

static void cmd_ls(const char *path)
{
    struct sys_dirent ent;
    int fd = sys_open(path, O_RDONLY);
    int r;

    if (fd < 0) {
        out_error(path, fd);
        return;
    }
    while ((r = sys_readdir(fd, &ent)) == 1) {
        if (ent.type == FS_TYPE_DIR) {
            out(ESC "[36m");
        } else if (ent.type == FS_TYPE_DEV) {
            out(ESC "[33m");
        }
        out(ent.name);
        out(ent.type == FS_TYPE_DIR ? "/" ESC "[0m\n" : ESC "[0m\n");
    }
    if (r < 0) {
        out_error(path, r);
    }
    (void)sys_close(fd);
}

static void cmd_cat(const char *path)
{
    static char buf[128];
    struct sys_stat st;
    int fd;
    int n;

    st.type = FS_TYPE_FILE;
    n = sys_stat(path, &st);
    if (n == 0 && st.type == FS_TYPE_DEV && str_eq(path + str_len(path) - 3, "tty")) {
        out("(tty'yi cat ile okumak klavyeyi bekletir; atlandi)\n");
        return;
    }
    fd = sys_open(path, O_RDONLY);
    if (fd < 0) {
        out_error(path, fd);
        return;
    }
    while ((n = sys_read(fd, buf, sizeof buf)) > 0) {
        (void)sys_write(1, buf, (uint32_t)n);
        if (st.type == FS_TYPE_DEV) {
            break;              /* aygitta dosya sonu yok: bir kez oku */
        }
    }
    if (n < 0) {
        out_error(path, n);
    }
    (void)sys_close(fd);
}

/* "yazi" ya da "yazi > yol". Dosyaya yazarken sona satir sonu eklenir. */
static void cmd_echo(char *args)
{
    char    *path = 0;
    uint32_t mode = O_TRUNC;
    uint32_t len;
    int      fd = 1;
    int      r;

    for (uint32_t i = 0; args[i] != '\0'; i++) {
        if (args[i] == '>') {
            args[i] = '\0';
            path = &args[i + 1];
            if (*path == '>') {         /* ">>": sona ekle */
                mode = O_APPEND;
                path++;
            }
            while (*path == ' ') {
                path++;
            }
            break;
        }
    }
    len = str_len(args);
    while (len > 0 && args[len - 1] == ' ') {
        len--;
    }
    args[len++] = '\n';         /* satirin sonundaki 0'in ya da '>' nin yerine */
    if (path != 0) {
        if (*path == '\0') {
            out("kullanim: echo yazi > dosya\n");
            return;
        }
        fd = sys_open(path, O_WRONLY | O_CREAT | mode);
        if (fd < 0) {
            out_error(path, fd);
            return;
        }
    }
    r = sys_write(fd, args, len);
    if (r < 0) {
        out_error(path != 0 ? path : "echo", r);
    }
    if (path != 0) {
        (void)sys_close(fd);
    }
}

/* Satiri komut adi ve argumanlar olarak boler; argumanlarin basini dondurur. */
static char *split_command(char *line)
{
    while (*line != '\0' && *line != ' ') {
        line++;
    }
    if (*line == ' ') {
        *line++ = '\0';
        while (*line == ' ') {
            line++;
        }
    }
    return line;
}

static void prompt(void)
{
    static char cwd[FS_PATH_MAX];

    if (sys_getcwd(cwd, sizeof cwd) < 0) {
        cwd[0] = '?';
        cwd[1] = '\0';
    }
    out(ESC "[32mtermos" ESC "[0m:" ESC "[36m");
    out(cwd);
    out(ESC "[0m$ ");
}

void demo_task(void *arg)
{
    static char line[LINE_MAX];
    char *args;
    int n;

    (void)arg;
    banner();
    for (;;) {
        prompt();
        n = sys_read(0, line, sizeof line - 2);
        if (n <= 0) {
            continue;
        }
        if (line[n - 1] == '\n') {
            n--;
        }
        line[n] = '\0';
        demo_last_len = (uint32_t)n;
        for (uint32_t i = 0; i < sizeof demo_last; i++) {
            demo_last[i] = (uint8_t)(i < (uint32_t)n ? line[i] : 0);
        }
        demo_lines++;

        if (n == 0) {
            continue;
        }
        args = split_command(line);
        if (str_eq(line, "temizle")) {
            out(ESC "[2J");
        } else if (str_eq(line, "sure")) {
            out("acilistan beri ");
            out_u32(sys_uptime_ms() / 1000u);
            out(" saniye\n");
        } else if (str_eq(line, "ham")) {
            raw_demo();
        } else if (str_eq(line, "ls")) {
            cmd_ls(*args != '\0' ? args : ".");
        } else if (str_eq(line, "cat")) {
            if (*args == '\0') {
                out("kullanim: cat dosya\n");
            } else {
                cmd_cat(args);
            }
        } else if (str_eq(line, "echo")) {
            cmd_echo(args);
        } else if (str_eq(line, "cd")) {
            n = sys_chdir(*args != '\0' ? args : "/");
            if (n < 0) {
                out_error(args, n);
            }
        } else if (str_eq(line, "mkdir") || str_eq(line, "rm") || str_eq(line, "touch")) {
            if (*args == '\0') {
                out("kullanim: mkdir | rm | touch  yol\n");
            } else {
                if (line[0] == 'm') {
                    n = sys_mkdir(args);
                } else if (line[0] == 'r') {
                    n = sys_unlink(args);
                } else {
                    n = sys_open(args, O_WRONLY | O_CREAT);
                    if (n >= 0) {
                        n = sys_close(n);
                    }
                }
                if (n < 0) {
                    out_error(args, n);
                }
            }
        } else if (str_eq(line, "mv")) {
            char *to = split_command(args);

            if (*args == '\0' || *to == '\0') {
                out("kullanim: mv eski yeni\n");
            } else if ((n = sys_rename(args, to)) < 0) {
                out_error(args, n);
            }
        } else if (str_eq(line, "sync")) {
            n = sys_sync();             /* ~1-2 s: flash sektoru silinirken sistem durur */
            if (n < 0) {
                out_error("sync", n);
            } else if (n == 1) {
                out("degisiklik yok: flash'a yazilmadi\n");
            } else {
                out(ESC "[32mflash'a kaydedildi" ESC "[0m (ayrinti: cat /proc/fs)\n");
            }
        } else if (str_eq(line, "pwd")) {
            static char cwd[FS_PATH_MAX];

            if (sys_getcwd(cwd, sizeof cwd) >= 0) {
                out(cwd);
                out("\n");
            }
        } else {
            out(ESC "[31m");
            out(line);
            out(": boyle bir komut yok" ESC "[0m\n");
        }
        demo_cmds_done++;
    }
}
