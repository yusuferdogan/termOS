/*
 * shell.c — TermOS komut satiri (ayricaliksiz uygulama; yalnizca sistem cagrilari)
 *
 * Bir satirin yolculugu:
 *
 *   klavye -> lineedit (duzenleme, gecmis) -> parse (sozcuklere bol, tirnak,
 *   '>' yonlendirme, '#' yorum) -> komut tablosunda ara -> komutu calistir
 *
 * Yonlendirme: "komut > dosya" ya da ">> dosya" her komutta calisir. Komutlar
 * ciktilarini dogrudan fd 1'e degil out() ile "gecerli cikis"a yazar; shell
 * komuttan once gecerli cikisi dosyaya cevirir, sonra geri alir. (Unix'te
 * bunu cekirdek dup2 ile yapar; bizde o cagri olmadigi icin shell'in icinde.)
 * Hata iletileri her zaman ekrana (fd 2) gider. Dosyaya giden ciktiya renk
 * kodu yazilmaz.
 *
 * Betikler: "sh dosya" dosyayi satir satir ayni yoldan gecirir. Acilista
 * /etc/rc calisir. Hatali satir iletisi "dosya:satir:" ile baslar ve betik
 * surer. Derlenmis program calistirma yok: her komut bu dosyadaki bir fonksiyon.
 *
 * Yeni komut eklemek: bir cmd_* fonksiyonu yaz, commands[] tablosuna satir ekle.
 */
#include "shell.h"
#include "snake.h"
#include "cube.h"
#include "edit.h"
#include "errtext.h"
#include "fmt.h"
#include "lineedit.h"
#include "syscall.h"
#include "top.h"

#define ESC             "\x1b"
#define SGR_RESET       ESC "[0m"
#define IO_CHUNK        128
#define PROMPT_CWD_MAX  40      /* istemde gosterilen yolun en fazla boyu */
#define LS_SIZE_WIDTH   6
#define HELP_NAME_WIDTH 8
#define HELP_ARGS_WIDTH 20

volatile uint32_t sh_lines;
volatile uint32_t sh_last_len;
volatile uint8_t  sh_last[16];
volatile uint32_t sh_cmds_done;

typedef struct {
    int   argc;
    char *argv[SH_ARGS_MAX];
    char *redir;                /* yonlendirme hedefi; yoksa 0 */
    int   append;               /* ">>" */
} parsed_t;

typedef struct {
    const char *name;
    const char *args;           /* kullanim satiri icin */
    const char *help;
    int (*fn)(int argc, char **argv);
    int  min_args;              /* komut adi haric */
    int  max_args;
} command_t;

/* ---- durum ---- */
static lineedit_t editor;
static int  out_fd = 1;         /* gecerli cikis */
static int  out_is_tty = 1;
static int  out_fail;           /* gecerli cikisa yazarken alinan ilk hata */
static char base_sgr[8];        /* "color" komutunun sectigi renk ("" = varsayilan) */

static char        script_line[SH_DEPTH_MAX][LE_LINE_MAX];
static const char *script_name[SH_DEPTH_MAX];
static uint32_t    script_lineno[SH_DEPTH_MAX];
static uint32_t    script_depth;        /* 0: klavyeden */

static char path_buf[FS_PATH_MAX];      /* gecici yol (ls -l, led) */
static char io_buf[IO_CHUNK];

/* ---------------------------------------------------------------- yazi yardimcilari */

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

static int str_ends(const char *s, const char *tail)
{
    uint32_t ls = str_len(s);
    uint32_t lt = str_len(tail);

    return ls >= lt && str_eq(s + ls - lt, tail);
}

/* path_buf'a a + b yazar (0 ile biter; sigmayan kismi atilir). */
static void path_join(const char *a, const char *b)
{
    strbuf_t sb;

    sb_init(&sb, path_buf, sizeof path_buf - 1);
    sb_puts(&sb, a);
    sb_puts(&sb, b);
    path_buf[sb.len] = '\0';
}

/* ---------------------------------------------------------------- cikis */

static void out_n(const char *s, uint32_t n)
{
    int r;

    if (n == 0 || out_fail != 0) {
        return;
    }
    r = sys_write(out_fd, s, n);
    if (r < 0) {
        out_fail = r;
    } else if ((uint32_t)r < n) {
        out_fail = -E_NOSPC;            /* dosya sistemi sigdigi kadarini yazdi */
    }
}

static void out(const char *s)
{
    out_n(s, str_len(s));
}

static void out_u32(uint32_t v)
{
    char num[12];

    (void)fmt_u32(v, num);
    out(num);
}

/* Renk dizisi: yalnizca cikis ekransa. */
static void out_color(const char *sgr)
{
    if (out_is_tty) {
        out(sgr);
    }
}

static void out_reset(void)
{
    if (out_is_tty) {
        out(SGR_RESET);
        out(base_sgr);
    }
}

static void err_puts(const char *s)
{
    (void)sys_write(2, s, str_len(s));
}

/* Kirmizi hata satiri: "[betik:satir: ]ne: ileti". Betik icindeyse yerini de yazar. */
static void fail_msg(const char *what, const char *msg)
{
    char num[12];

    err_puts(ESC "[31m");
    if (script_depth > 0) {
        err_puts(script_name[script_depth - 1]);
        err_puts(":");
        (void)fmt_u32(script_lineno[script_depth - 1], num);
        err_puts(num);
        err_puts(": ");
    }
    err_puts(what);
    err_puts(": ");
    err_puts(msg);
    err_puts(SGR_RESET);
    err_puts(base_sgr);
    err_puts("\n");
}

static int fail(const char *what, int err)
{
    fail_msg(what, err_text(err));
    return err;
}

/* ---------------------------------------------------------------- ayristirma */

/* Satiri yerinde sozcuklere boler. Kurallar:
 *   - sozcukler bosluk / tab ile ayrilir; "cift tirnak" icindeki bosluk, '>'
 *     ve '#' siradan karakterdir (tirnaklar sozcuge girmez)
 *   - sozcuk basindaki '#' satirin kalanini yorum yapar
 *   - '>' ya da ">>" ardindaki sozcuk yonlendirme hedefidir
 * 0 ya da -E_INVAL (ileti basilir). */
static int parse(char *line, parsed_t *p)
{
    uint32_t r = 0;             /* okuma yeri */
    uint32_t w = 0;             /* yazma yeri (w <= r: tirnaklar atildigi icin geride kalir) */
    int in_word = 0;
    int in_quote = 0;
    int want_redir = 0;

    p->argc = 0;
    p->redir = 0;
    p->append = 0;
    for (;;) {
        char c = line[r];

        if (c == '\0') {
            break;
        }
        r++;
        if (in_quote && c != '"') {
            line[w++] = c;
            continue;
        }
        if (c == ' ' || c == '\t' || c == '>' || (c == '#' && !in_word)) {
            if (in_word) {
                line[w++] = '\0';
                in_word = 0;
            }
            if (c == '#') {
                break;
            }
            if (c == '>') {
                if (p->redir != 0 || want_redir) {
                    fail_msg("yonlendirme", "birden fazla '>' olamaz");
                    return -E_INVAL;
                }
                if (line[r] == '>') {
                    p->append = 1;
                    r++;
                }
                want_redir = 1;
            }
            continue;
        }
        if (!in_word) {                 /* yeni sozcuk basliyor */
            in_word = 1;
            if (want_redir) {
                p->redir = &line[w];
                want_redir = 0;
            } else if (p->argc < SH_ARGS_MAX) {
                p->argv[p->argc++] = &line[w];
            } else {
                fail_msg("satir", "cok fazla sozcuk (en fazla 8)");
                return -E_INVAL;
            }
        }
        if (c == '"') {
            in_quote = !in_quote;
        } else {
            line[w++] = c;
        }
    }
    if (in_quote) {
        fail_msg("satir", "tirnak kapatilmamis");
        return -E_INVAL;
    }
    if (in_word) {
        line[w] = '\0';
    }
    if (want_redir) {
        fail_msg("yonlendirme", "'>' den sonra dosya adi yok");
        return -E_INVAL;
    }
    return 0;
}

/* ---------------------------------------------------------------- dosya komutlari */

/* Dosyanin tamamini gecerli cikisa kopyalar. */
static int copy_out(const char *path)
{
    struct sys_stat st;
    int fd;
    int n;

    st.type = FS_TYPE_FILE;
    n = sys_stat(path, &st);
    if (n == 0 && st.type == FS_TYPE_DEV && str_ends(path, "tty")) {
        fail_msg(path, "klavyeyi bekletir; atlandi");
        return -E_INVAL;
    }
    fd = sys_open(path, O_RDONLY);
    if (fd < 0) {
        return fail(path, fd);
    }
    while ((n = sys_read(fd, io_buf, sizeof io_buf)) > 0) {
        out_n(io_buf, (uint32_t)n);
        if (st.type == FS_TYPE_DEV) {
            break;                      /* aygitta dosya sonu yok: bir kez oku */
        }
    }
    (void)sys_close(fd);
    return n < 0 ? fail(path, n) : 0;
}

static int cmd_cat(int argc, char **argv)
{
    int result = 0;

    for (int i = 1; i < argc; i++) {
        int r = copy_out(argv[i]);

        if (r < 0) {
            result = r;
        }
    }
    return result;
}

static void ls_entry(const char *dir, const struct sys_dirent *ent, int detail)
{
    struct sys_stat st;
    char num[LS_SIZE_WIDTH + 1];

    if (detail) {
        path_join(dir, "/");
        path_join(path_buf, ent->name);
        out(ent->type == FS_TYPE_DIR ? "d " : ent->type == FS_TYPE_DEV ? "c " : "- ");
        if (ent->type == FS_TYPE_FILE && sys_stat(path_buf, &st) == 0) {
            fmt_u32_pad(st.size, num, LS_SIZE_WIDTH, ' ');
            out(num);
        } else {
            out("     -");
        }
        out("  ");
    }
    if (ent->type == FS_TYPE_DIR) {
        out_color(ESC "[36m");
    } else if (ent->type == FS_TYPE_DEV) {
        out_color(ESC "[33m");
    }
    out(ent->name);
    if (ent->type == FS_TYPE_DIR) {
        out("/");
    }
    if (ent->type != FS_TYPE_FILE) {
        out_reset();
    }
    out("\n");
}

static int cmd_ls(int argc, char **argv)
{
    struct sys_dirent ent;
    struct sys_stat st;
    const char *path = ".";
    int detail = 0;
    int fd;
    int r;

    for (int i = 1; i < argc; i++) {
        if (str_eq(argv[i], "-l")) {
            detail = 1;
        } else {
            path = argv[i];
        }
    }
    r = sys_stat(path, &st);
    if (r < 0) {
        return fail(path, r);
    }
    if (st.type != FS_TYPE_DIR) {       /* tek dosya: yalnizca kendisi */
        out(path);
        if (detail && st.type == FS_TYPE_FILE) {
            out("  ");
            out_u32(st.size);
            out(" bayt");
        }
        out("\n");
        return 0;
    }
    fd = sys_open(path, O_RDONLY);
    if (fd < 0) {
        return fail(path, fd);
    }
    while ((r = sys_readdir(fd, &ent)) == 1) {
        ls_entry(path, &ent, detail);
    }
    (void)sys_close(fd);
    return r < 0 ? fail(path, r) : 0;
}

static int cmd_echo(int argc, char **argv)
{
    for (int i = 1; i < argc; i++) {
        if (i > 1) {
            out(" ");
        }
        out(argv[i]);
    }
    out("\n");
    return 0;
}

static int cmd_cd(int argc, char **argv)
{
    const char *path = argc > 1 ? argv[1] : SH_HOME;
    int r = sys_chdir(path);

    return r < 0 ? fail(path, r) : 0;
}

static int cmd_pwd(int argc, char **argv)
{
    int r = sys_getcwd(path_buf, sizeof path_buf);

    (void)argc;
    (void)argv;
    if (r < 0) {
        return fail("pwd", r);
    }
    out(path_buf);
    out("\n");
    return 0;
}

/* mkdir, rm, touch: her arguman icin ayni islem; biri basarisiz olsa da digerleri denenir. */
static int cmd_each(int argc, char **argv)
{
    int result = 0;

    for (int i = 1; i < argc; i++) {
        int r;

        if (argv[0][0] == 'm') {
            r = sys_mkdir(argv[i]);
        } else if (argv[0][0] == 'r') {
            r = sys_unlink(argv[i]);
        } else {                        /* touch: yoksa olustur, varsa dokunma */
            r = sys_open(argv[i], O_WRONLY | O_CREAT);
            if (r >= 0) {
                r = sys_close(r);
            }
        }
        if (r < 0) {
            result = fail(argv[i], r);
        }
    }
    return result;
}

static int cmd_mv(int argc, char **argv)
{
    int r = sys_rename(argv[1], argv[2]);

    (void)argc;
    return r < 0 ? fail(r == -E_EXIST ? argv[2] : argv[1], r) : 0;
}

static int cmd_sync(int argc, char **argv)
{
    int r = sys_sync();                 /* ~1 s: flash sektoru silinirken sistem durur */

    (void)argc;
    (void)argv;
    if (r < 0) {
        return fail("sync", r);
    }
    if (r == 1) {
        out("degisiklik yok: flash'a yazilmadi\n");
    } else {
        out_color(ESC "[32m");
        out("flash'a kaydedildi");
        out_reset();
        out(" (ayrinti: df)\n");
    }
    return 0;
}

/* df, ps, free, uptime: /proc altindaki bir dosyayi basar. */
static int cmd_proc(int argc, char **argv)
{
    (void)argc;
    switch (argv[0][0]) {
    case 'd':   return copy_out("/proc/fs");
    case 'p':   return copy_out("/proc/tasks");
    case 'f':   return copy_out("/proc/meminfo");
    default:    return copy_out("/proc/uptime");
    }
}

/* ---------------------------------------------------------------- led, color, clear */

static const struct {
    const char *tr;
    const char *en;
} led_names[] = {
    { "yesil", "green" }, { "turuncu", "orange" }, { "kirmizi", "red" }, { "mavi", "blue" },
};

#define LED_NAME_COUNT  (sizeof led_names / sizeof led_names[0])

static void led_path(uint32_t i)
{
    path_join("/dev/led_", led_names[i].en);
}

static int cmd_led(int argc, char **argv)
{
    int fd;
    int r;

    if (argc == 1) {                    /* dordunun durumu */
        for (uint32_t i = 0; i < LED_NAME_COUNT; i++) {
            out(led_names[i].tr);
            out(": ");
            led_path(i);
            r = copy_out(path_buf);
            if (r < 0) {
                return r;
            }
        }
        return 0;
    }
    if (argc != 3 || (!str_eq(argv[2], "on") && !str_eq(argv[2], "off"))) {
        fail_msg("kullanim", "led [yesil|turuncu|kirmizi|mavi on|off]");
        return -E_INVAL;
    }
    for (uint32_t i = 0; i < LED_NAME_COUNT; i++) {
        if (str_eq(argv[1], led_names[i].tr) || str_eq(argv[1], led_names[i].en)) {
            led_path(i);
            fd = sys_open(path_buf, O_WRONLY);
            if (fd < 0) {
                return fail(path_buf, fd);
            }
            r = sys_write(fd, argv[2], str_len(argv[2]));
            (void)sys_close(fd);
            return r < 0 ? fail(path_buf, r) : 0;
        }
    }
    fail_msg(argv[1], "boyle bir LED yok (yesil, turuncu, kirmizi, mavi)");
    return -E_INVAL;
}

/* ANSI renk numarasi sirasiyla (30 + i) */
static const char *const color_names[] = {
    "siyah", "kirmizi", "yesil", "sari", "mavi", "mor", "camgobegi", "beyaz",
};

#define COLOR_COUNT     (sizeof color_names / sizeof color_names[0])
#define COLOR_DEFAULT   7u

static void color_sgr(char *dst, uint32_t i)
{
    dst[0] = 0x1B;
    dst[1] = '[';
    dst[2] = '3';
    dst[3] = (char)('0' + i);
    dst[4] = 'm';
    dst[5] = '\0';
}

static int cmd_color(int argc, char **argv)
{
    char sgr[8];

    if (argc == 1) {
        for (uint32_t i = 1; i < COLOR_COUNT; i++) {
            color_sgr(sgr, i);
            out_color(sgr);
            out(color_names[i]);
            out(" ");
        }
        out_reset();
        out("\n");
        return 0;
    }
    for (uint32_t i = 1; i < COLOR_COUNT; i++) {       /* siyah secilemez: yazi gorunmezdi */
        if (str_eq(argv[1], color_names[i])) {
            if (i == COLOR_DEFAULT) {
                base_sgr[0] = '\0';
            } else {
                color_sgr(base_sgr, i);
            }
            out_reset();
            return 0;
        }
    }
    fail_msg(argv[1], "boyle bir renk yok (liste icin: color)");
    return -E_INVAL;
}

static int cmd_clear(int argc, char **argv)
{
    (void)argc;
    (void)argv;
    out_color(ESC "[2J" ESC "[H");
    return 0;
}

/* Tam ekran calisan ya da sistemi durduran komutlar betikten ve yonlendirmeyle calismaz
 * (/etc/rc icindeki bir "reboot" karti sonsuz donguye sokardi). 1: calisabilir. */
static int interactive_only(const char *name)
{
    if (!out_is_tty || script_depth > 0) {
        fail_msg(name, "yalnizca klavyeden, yonlendirme olmadan calisir");
        return 0;
    }
    return 1;
}

static int cmd_edit(int argc, char **argv)
{
    int r;

    (void)argc;
    if (!interactive_only("edit")) {
        return -E_INVAL;
    }
    r = edit_main(argv[1]);             /* kullanici cikana kadar donmez */
    return r < 0 ? fail(argv[1], r) : 0;
}

static int cmd_top(int argc, char **argv)
{
    int r;

    (void)argc;
    (void)argv;
    if (!interactive_only("top")) {
        return -E_INVAL;
    }
    r = top_main();                     /* q'ya basilana kadar donmez */
    return r < 0 ? fail("/proc/tasks", r) : 0;
}

static int cmd_cube(int argc, char **argv)
{
    int wire = 0;
    int r;

    if (argc > 1) {
        if (argv[1][0] != '-' || argv[1][1] != 'w' || argv[1][2] != '\0') {
            fail_msg("cube", "kullanim: cube [-w]");
            return -E_INVAL;
        }
        wire = 1;
    }
    if (!interactive_only("cube")) {
        return -E_INVAL;
    }
    r = cube_main(wire);                /* q'ya basilana kadar donmez */
    return r < 0 ? fail("/dev/gfx", r) : 0;
}

static int cmd_snake(int argc, char **argv)
{
    (void)argc;
    (void)argv;
    if (!interactive_only("snake")) {
        return -E_INVAL;
    }
    (void)snake_main();                 /* q'ya basilana kadar donmez */
    return 0;
}

/* Once dosya sistemini kaydeder: reset RAM'deki degisiklikleri siler. */
static int cmd_reboot(int argc, char **argv)
{
    int r;

    (void)argc;
    (void)argv;
    if (!interactive_only("reboot")) {
        return -E_INVAL;
    }
    out("Dosya sistemi kaydediliyor, sonra yeniden baslatilacak...\n");
    r = sys_sync();
    if (r < 0) {
        fail_msg("reboot", "kaydedilemedi, yeniden baslatilmadi (RESET dugmesi kaydetmeden baslatir)");
        return r;
    }
    return sys_reboot();                /* kartta donmez */
}

/* Bilerek hata olusturur (cekirdekte tanimsiz komut): panik ekranini gosterir.
 * Gercek bir cokme gibidir: kaydedilmemis dosya degisiklikleri kaybolur. */
static int cmd_panic(int argc, char **argv)
{
    (void)argc;
    (void)argv;
    if (!interactive_only("panic")) {
        return -E_INVAL;
    }
    return sys_panic();                 /* kartta donmez */
}

/* Henuz yazilmamis komutlar: adlari tabloda durur ki "help" yol haritasini gostersin. */
static int cmd_later(int argc, char **argv)
{
    (void)argc;
    fail_msg(argv[0], "bu komut henuz yazilmadi (help'e bak)");
    return -E_NOSYS;
}

/* ---------------------------------------------------------------- betikler */

static int run_script(const char *path)
{
    struct sys_stat st;
    char    *line;
    uint32_t len = 0;
    int      too_long = 0;
    int      fd;
    int      r;

    if (script_depth >= SH_DEPTH_MAX) {
        fail_msg(path, "betikler cok derin ic ice (en fazla 3)");
        return -E_INVAL;
    }
    r = sys_stat(path, &st);
    if (r < 0) {
        return fail(path, r);
    }
    if (st.type != FS_TYPE_FILE) {
        fail_msg(path, "betik olarak calistirilamaz (dosya degil)");
        return -E_INVAL;
    }
    fd = sys_open(path, O_RDONLY);
    if (fd < 0) {
        return fail(path, fd);
    }
    line = script_line[script_depth];
    script_name[script_depth] = path;
    script_lineno[script_depth] = 0;
    script_depth++;
    for (;;) {
        char c;
        int  n = sys_read(fd, &c, 1);

        if (n == 1 && c != '\n') {
            if (c == '\r') {
                continue;               /* Windows satir sonu */
            }
            if (len < LE_LINE_MAX - 1) {
                line[len++] = c;
            } else {
                too_long = 1;
            }
            continue;
        }
        line[len] = '\0';               /* satir sonu ya da dosya sonu */
        script_lineno[script_depth - 1]++;
        if (too_long) {
            fail_msg("satir", "cok uzun (en fazla 127 karakter), atlandi");
        } else if (len > 0) {
            (void)shell_exec(line);     /* hatali satir betigi durdurmaz */
        }
        len = 0;
        too_long = 0;
        if (n != 1) {
            break;
        }
    }
    script_depth--;
    (void)sys_close(fd);
    return 0;
}

static int cmd_sh(int argc, char **argv)
{
    (void)argc;
    return run_script(argv[1]);
}

/* ---------------------------------------------------------------- komut tablosu */

static int cmd_help(int argc, char **argv);

static const command_t commands[] = {
    { "help",   "[komut]",          "komutlari listeler",                       cmd_help,  0, 1 },
    { "ls",     "[-l] [yol]",       "klasoru listeler (-l: tur ve boyut)",      cmd_ls,    0, 2 },
    { "cd",     "[yol]",            "calisma dizinini degistirir (bos: /home)", cmd_cd,    0, 1 },
    { "pwd",    "",                 "calisma dizinini yazar",                   cmd_pwd,   0, 0 },
    { "cat",    "dosya...",         "dosyalari ekrana basar",                   cmd_cat,   1, 7 },
    { "echo",   "[yazi...]",        "yaziyi basar (echo a > dosya)",            cmd_echo,  0, 7 },
    { "mkdir",  "yol...",           "klasor olusturur",                         cmd_each,  1, 7 },
    { "rm",     "yol...",           "dosya ya da bos klasor siler",             cmd_each,  1, 7 },
    { "mv",     "eski yeni",        "tasir / yeniden adlandirir",               cmd_mv,    2, 2 },
    { "touch",  "yol...",           "bos dosya olusturur",                      cmd_each,  1, 7 },
    { "sh",     "dosya",            "betigi satir satir calistirir",            cmd_sh,    1, 1 },
    { "sync",   "",                 "dosya sistemini flash'a kaydeder",         cmd_sync,  0, 0 },
    { "df",     "",                 "disk kullanimi ve kayit durumu",           cmd_proc,  0, 0 },
    { "ps",     "",                 "gorevler",                                 cmd_proc,  0, 0 },
    { "free",   "",                 "bellek kullanimi",                         cmd_proc,  0, 0 },
    { "uptime", "",                 "acilistan beri gecen sure",                cmd_proc,  0, 0 },
    { "led",    "[renk on|off]",    "kart LED'lerini gosterir / degistirir",    cmd_led,   0, 2 },
    { "color",  "[renk]",           "yazi rengini secer (bos: liste)",          cmd_color, 0, 1 },
    { "clear",  "",                 "ekrani temizler (Ctrl+L de olur)",         cmd_clear, 0, 0 },
    { "edit",   "dosya",            "metin editoru (Ctrl+S kaydet, Ctrl+Q cik)", cmd_edit,  1, 1 },
    { "top",    "",                 "canli gorev listesi ve %CPU (q: cikis)",   cmd_top,   0, 0 },
    { "reboot", "",                 "kaydeder ve yeniden baslatir",             cmd_reboot, 0, 0 },
    { "panic",  "",                 "bilerek hata olusturur: panik ekrani",     cmd_panic, 0, 0 },
    { "cube",   "[-w]",             "donen 3B kup; -w tel kafes (q: cikis)",    cmd_cube,  0, 1 },
    { "snake",  "",                 "yilan oyunu (oklar; p: duraklat, q: cikis)", cmd_snake, 0, 0 },
    { "accel",  "",                 "ivmeolcer (surucusuyle birlikte)",         cmd_later, 0, 7 },
};

static const uint32_t command_count = sizeof commands / sizeof commands[0];

static const command_t *find_command(const char *name)
{
    for (uint32_t i = 0; i < command_count; i++) {
        if (str_eq(name, commands[i].name)) {
            return &commands[i];
        }
    }
    return 0;
}

static void help_line(const command_t *c)
{
    char field[HELP_ARGS_WIDTH + 2];
    strbuf_t sb;

    sb_init(&sb, field, sizeof field);
    sb_field(&sb, c->name, HELP_NAME_WIDTH);
    out_color(c->fn == cmd_later ? ESC "[34m" : ESC "[33m");
    out_n(field, sb.len);
    out_reset();
    sb_init(&sb, field, sizeof field);
    sb_field(&sb, c->args, HELP_ARGS_WIDTH);
    out_n(field, sb.len);
    out(c->help);
    out("\n");
}

static int cmd_help(int argc, char **argv)
{
    const command_t *c;

    if (argc > 1) {
        c = find_command(argv[1]);
        if (c == 0) {
            fail_msg(argv[1], "boyle bir komut yok");
            return -E_NOENT;
        }
        help_line(c);
        return 0;
    }
    for (uint32_t i = 0; i < command_count; i++) {
        help_line(&commands[i]);
    }
    out("Yonlendirme: komut > dosya, komut >> dosya.  Yorum: # ...  Tirnak: \"a b\"\n");
    out("Tuslar: oklar, Home/End, Yukari/Asagi = gecmis, Ctrl+C iptal, Ctrl+U sil\n");
    return 0;
}

/* ---------------------------------------------------------------- calistirma */

int shell_exec(char *line)
{
    parsed_t p;
    const command_t *c = 0;
    int saved_fd = out_fd;
    int saved_tty = out_is_tty;
    int saved_fail = out_fail;
    int r = parse(line, &p);

    if (r < 0) {
        return r;
    }
    if (p.argc == 0 && p.redir == 0) {
        return 0;                       /* bos satir ya da yalnizca yorum */
    }
    if (p.argc > 0) {
        c = find_command(p.argv[0]);
        if (c == 0) {
            fail_msg(p.argv[0], "boyle bir komut yok (liste icin: help)");
            return -E_NOENT;
        }
        if (p.argc - 1 < c->min_args || p.argc - 1 > c->max_args) {
            err_puts("kullanim: ");
            err_puts(c->name);
            err_puts(" ");
            err_puts(c->args);
            err_puts("\n");
            return -E_INVAL;
        }
    }
    if (p.redir != 0) {                 /* komuttan once: gecerli cikisi dosyaya cevir */
        int fd = sys_open(p.redir, O_WRONLY | O_CREAT | (p.append ? O_APPEND : O_TRUNC));

        if (fd < 0) {
            return fail(p.redir, fd);
        }
        out_fd = fd;
        out_is_tty = 0;
        out_fail = 0;
    }
    if (c != 0) {
        r = c->fn(p.argc, p.argv);
    }
    if (p.redir != 0) {
        int wrote = out_fail;

        (void)sys_close(out_fd);
        out_fd = saved_fd;
        out_is_tty = saved_tty;
        out_fail = saved_fail;
        if (wrote < 0) {
            r = fail(p.redir, wrote);
        }
    }
    return r;
}

/* Istemi basar; kapladigi sutun sayisini dondurur. Uzun yolun basi "..." olur. */
static uint32_t prompt(void)
{
    const char *cwd = path_buf;
    uint32_t len;
    int r = sys_getcwd(path_buf, sizeof path_buf);

    if (r < 0) {
        path_buf[0] = '?';
        path_buf[1] = '\0';
    }
    len = str_len(cwd);
    out(ESC "[32mtermos" SGR_RESET ":" ESC "[36m");
    if (len > PROMPT_CWD_MAX) {
        cwd += len - (PROMPT_CWD_MAX - 3);
        len = PROMPT_CWD_MAX;
        out("...");
    }
    out(cwd);
    out_reset();
    out("$ ");
    return 7u + len + 2u;               /* "termos:" + yol + "$ " */
}

static void editor_out(void *ctx, const char *buf, uint32_t len)
{
    (void)ctx;
    (void)sys_write(1, buf, len);
}

void shell_main(void)
{
    struct sys_stat st;
    uint8_t key;
    int     state;

    out_fd = 1;
    out_is_tty = 1;
    out_fail = 0;
    script_depth = 0;
    le_init(&editor, editor_out, 0);

    out(ESC "[44;37m TermOS shell " SGR_RESET "  komutlar icin: help\n");
    if (sys_stat(SH_RC_PATH, &st) == 0) {
        (void)run_script(SH_RC_PATH);
    }
    (void)sys_chdir(SH_HOME);           /* yoksa "/" de kalir */

    for (;;) {
        (void)sys_tty_mode(TTY_MODE_RAW);       /* tuslar tek tek, yankiyi duzenleyici yapar */
        out_fail = 0;
        le_begin(&editor, prompt());
        do {
            /* Ekran koruyucu: istemde uzun sure tus gelmezse kup doner. Baslayamazsa
             * (FPGA cevap vermiyor) sessizce gecilir; bir sonraki sure dolumunda yine denenir. */
            if (sys_poll(0, CUBE_SAVER_MS) == 0) {
                (void)cube_saver();
                state = LE_MORE;
                continue;
            }
            if (sys_read(0, &key, 1) != 1) {
                return;                 /* giris bitti (yalnizca testlerde) */
            }
            state = le_key(&editor, key);
            if (state == LE_CLEAR) {
                (void)prompt();
                le_refresh(&editor);
            }
        } while (state != LE_DONE && state != LE_CANCEL);      /* Ctrl+C: satir bos doner */
        sh_last_len = editor.len;
        for (uint32_t i = 0; i < sizeof sh_last; i++) {
            sh_last[i] = (uint8_t)(i < editor.len ? editor.buf[i] : 0);
        }
        sh_lines++;
        (void)shell_exec(editor.buf);
        sh_cmds_done++;
    }
}

void shell_task(void *arg)
{
    (void)arg;
    for (;;) {
        shell_main();
    }
}
