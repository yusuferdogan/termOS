/*
 * top.c — canli gorev listesi
 *
 * Saniyede bir /proc/tasks dosyasini okur ve her gorevin o saniyede islemciyi
 * ne kadar kullandigini gosterir. Yalnizca sistem cagrilarini kullanir
 * (ayricaliksiz calisir, PC'de sinanir: tests/test_top.c).
 *
 * %CPU nasil bulunur: cekirdek her tick'te (1 ms) o anda calisan gorevin
 * sayacini bir artirir; /proc/tasks bu sayaci "CPU(ms)" sutununda verir.
 * top iki okuma arasindaki FARKI alir:
 *
 *      %CPU = gorevin farki / butun gorevlerin farklarinin toplami
 *
 * Ilk karede onceki okuma olmadigi icin acilistan beri ortalama gorunur.
 * "idle" gorevinin payi bos kalan islemci zamanidir.
 *
 * Tus bekleme: sys_poll(0, 1000) en fazla 1 sn bekler; tus gelmezse ekran
 * yenilenir, gelirse okunur (q cikar, baska tus hemen yeniler).
 */
#include "top.h"
#include "fmt.h"
#include "syscall.h"

#define ESC             "\x1b"
#define KEY_CTRL_C      0x03
#define KEY_CTRL_Q      0x11

#define ROW_TITLE       1u
#define ROW_HEADER      3u
#define ROW_TASKS       4u      /* 4 .. 4 + OS_MAX_TASKS - 1 */
#define ROW_SUMMARY     (ROW_TASKS + OS_MAX_TASKS + 1u)
#define COLS            80u
#define NAME_MAX        14u
#define STATE_MAX       10u
#define STACK_MAX       12u
#define PER_MILLE       1000u
#define SCALE_LIMIT     0x3FFFFFu       /* bunun ustunde * 1000 tasar */

typedef struct {
    uint8_t  used;
    uint8_t  prio;
    char     name[NAME_MAX + 1];
    char     state[STATE_MAX + 1];
    char     stack[STACK_MAX + 1];
    uint32_t cpu;               /* acilistan beri (ms) */
    uint32_t delta;             /* son okumadan beri (ms) */
} task_row_t;

static task_row_t rows[OS_MAX_TASKS];
static uint32_t   prev_cpu[OS_MAX_TASKS];
static char       file_buf[1024];

/* ---------------------------------------------------------------- /proc/tasks */

static const char *skip_spaces(const char *p)
{
    while (*p == ' ') {
        p++;
    }
    return p;
}

/* Bosluga kadar olan sozcugu out'a kopyalar (en fazla max karakter). */
static const char *take_word(const char *p, char *out, uint32_t max)
{
    uint32_t n = 0;

    p = skip_spaces(p);
    while (*p != '\0' && *p != ' ' && *p != '\n') {
        if (n < max) {
            out[n++] = *p;
        }
        p++;
    }
    out[n] = '\0';
    return p;
}

/* 1: sayi okundu */
static int take_u32(const char **pp, uint32_t *out)
{
    const char *p = skip_spaces(*pp);
    uint32_t v = 0;

    if (*p < '0' || *p > '9') {
        return 0;
    }
    while (*p >= '0' && *p <= '9') {
        v = v * 10u + (uint32_t)(*p - '0');
        p++;
    }
    *pp = p;
    *out = v;
    return 1;
}

/* "NO AD DURUM ONC YIGIN CPU" satirini isler; bozuk satir atlanir. */
static void parse_line(const char *p)
{
    task_row_t row;
    uint32_t id;
    uint32_t prio;

    if (!take_u32(&p, &id) || id >= OS_MAX_TASKS) {
        return;                         /* baslik satiri da buradan cikar */
    }
    p = take_word(p, row.name, NAME_MAX);
    p = take_word(p, row.state, STATE_MAX);
    if (!take_u32(&p, &prio)) {
        return;
    }
    p = take_word(p, row.stack, STACK_MAX);
    if (!take_u32(&p, &row.cpu)) {
        return;
    }
    row.used = 1;
    row.prio = (uint8_t)prio;
    /* sayac geri gittiyse yuvada artik baska bir gorev var: sifirdan say */
    row.delta = row.cpu >= prev_cpu[id] ? row.cpu - prev_cpu[id] : row.cpu;
    prev_cpu[id] = row.cpu;
    rows[id] = row;
}

static int sample(void)
{
    uint32_t len = 0;
    int fd = sys_open("/proc/tasks", O_RDONLY);
    int n;

    if (fd < 0) {
        return fd;
    }
    while (len < sizeof file_buf - 1 &&
           (n = sys_read(fd, file_buf + len, sizeof file_buf - 1 - len)) > 0) {
        len += (uint32_t)n;
    }
    (void)sys_close(fd);
    file_buf[len] = '\0';

    for (uint32_t i = 0; i < OS_MAX_TASKS; i++) {
        rows[i].used = 0;
    }
    for (const char *p = file_buf; *p != '\0'; ) {
        parse_line(p);
        while (*p != '\0' && *p != '\n') {
            p++;
        }
        if (*p == '\n') {
            p++;
        }
    }
    for (uint32_t i = 0; i < OS_MAX_TASKS; i++) {
        if (!rows[i].used) {
            prev_cpu[i] = 0;            /* yuva bosaldi */
        }
    }
    return 0;
}

/* ---------------------------------------------------------------- cizim */

/* part / total, binde olarak (0..1000) */
static uint32_t per_mille(uint32_t part, uint32_t total)
{
    while (total > SCALE_LIMIT) {
        total >>= 1;
        part >>= 1;
    }
    return total == 0 ? 0 : part * PER_MILLE / total;
}

static void sb_goto(strbuf_t *sb, uint32_t row)
{
    sb_puts(sb, ESC "[");
    sb_u32(sb, row);
    sb_puts(sb, ";1H");
}

static void sb_percent(strbuf_t *sb, uint32_t pm)
{
    sb_u32_pad(sb, pm / 10u, 3, ' ');
    sb_putc(sb, '.');
    sb_u32(sb, pm % 10u);
}

static void flush(strbuf_t *sb)
{
    (void)sys_write(1, sb->buf, sb->len);
}

static void draw_title(void)
{
    char line[COLS + 32];
    char text[COLS + 1];
    strbuf_t sb;
    strbuf_t tb;
    uint32_t sec = sys_uptime_ms() / 1000u;

    sb_init(&tb, text, sizeof text);
    sb_puts(&tb, " top   calisma suresi ");
    sb_u32(&tb, sec / 3600u);
    sb_putc(&tb, ':');
    sb_u32_pad(&tb, sec / 60u % 60u, 2, '0');
    sb_putc(&tb, ':');
    sb_u32_pad(&tb, sec % 60u, 2, '0');
    sb_puts(&tb, "   yenileme 1 sn");
    text[tb.len] = '\0';

    sb_init(&sb, line, sizeof line);
    sb_goto(&sb, ROW_TITLE);
    sb_puts(&sb, ESC "[44;37m");
    sb_field(&sb, text, COLS - 9u);        /* + "q: cikis " = tam 80 sutun */
    sb_puts(&sb, "q: cikis ");
    sb_puts(&sb, ESC "[0m");
    flush(&sb);
}

static void draw_tasks(void)
{
    char line[COLS + 32];
    strbuf_t sb;
    uint32_t total = 0;
    uint32_t idle = 0;
    uint32_t count = 0;
    uint32_t row = ROW_TASKS;

    for (uint32_t i = 0; i < OS_MAX_TASKS; i++) {
        if (rows[i].used) {
            total += rows[i].delta;
            count++;
            if (rows[i].prio == OS_PRIO_IDLE) {
                idle += rows[i].delta;
            }
        }
    }

    sb_init(&sb, line, sizeof line);
    sb_goto(&sb, ROW_HEADER);
    sb_puts(&sb, ESC "[33m NO  AD              DURUM       ONC  YIGIN         %CPU" ESC "[0m" ESC "[K");
    flush(&sb);

    for (uint32_t i = 0; i < OS_MAX_TASKS; i++) {
        uint32_t pm;

        if (!rows[i].used) {
            continue;
        }
        pm = per_mille(rows[i].delta, total);
        sb_init(&sb, line, sizeof line);
        sb_goto(&sb, row++);
        sb_u32_pad(&sb, i, 3, ' ');
        sb_puts(&sb, "  ");
        sb_field(&sb, rows[i].name, NAME_MAX + 2u);
        sb_field(&sb, rows[i].state, STATE_MAX + 2u);
        sb_u32_pad(&sb, rows[i].prio, 3, ' ');
        sb_puts(&sb, "  ");
        sb_field(&sb, rows[i].stack, STACK_MAX);
        sb_percent(&sb, pm);
        sb_puts(&sb, "  ");
        for (uint32_t b = 0; b < pm * TOP_BAR_WIDTH / PER_MILLE; b++) {
            sb_putc(&sb, '#');
        }
        sb_puts(&sb, ESC "[K");
        flush(&sb);
    }
    while (row < ROW_TASKS + OS_MAX_TASKS) {    /* biten gorevlerin eski satirlari */
        sb_init(&sb, line, sizeof line);
        sb_goto(&sb, row++);
        sb_puts(&sb, ESC "[K");
        flush(&sb);
    }

    sb_init(&sb, line, sizeof line);
    sb_goto(&sb, ROW_SUMMARY);
    sb_puts(&sb, " gorev: ");
    sb_u32(&sb, count);
    sb_puts(&sb, "   islemci mesgul: %");
    sb_percent(&sb, total == 0 ? 0 : PER_MILLE - per_mille(idle, total));
    sb_puts(&sb, "   (kalan: idle)" ESC "[K");
    flush(&sb);
}

/* ---------------------------------------------------------------- ana dongu */

int top_main(void)
{
    static const char enter_seq[] = ESC "[0m" ESC "[2J" ESC "[?25l";
    static const char leave_seq[] = ESC "[0m" ESC "[2J" ESC "[H" ESC "[?25h";
    uint8_t key;
    int r;

    for (uint32_t i = 0; i < OS_MAX_TASKS; i++) {
        prev_cpu[i] = 0;
    }
    r = sample();
    if (r < 0) {
        return r;
    }
    (void)sys_write(1, enter_seq, sizeof enter_seq - 1);
    for (;;) {
        draw_title();
        draw_tasks();
        r = sys_poll(0, TOP_PERIOD_MS);
        if (r < 0) {
            return 0;
        }
        if (r > 0) {
            if (sys_read(0, &key, 1) != 1) {
                return 0;               /* dosya sonu (yalnizca testlerde): ekrana dokunma */
            }
            if (key == 'q' || key == 'Q' || key == KEY_ESC || key == KEY_CTRL_C || key == KEY_CTRL_Q) {
                break;
            }
        }
        if (sample() < 0) {
            break;
        }
    }
    (void)sys_write(1, leave_seq, sizeof leave_seq - 1);
    return 0;
}
