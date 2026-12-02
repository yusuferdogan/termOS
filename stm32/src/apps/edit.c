/*
 * edit.c — tam ekran metin editoru (nano benzeri; ayricaliksiz uygulama)
 *
 * Tampon: dosyanin tamami tek bir duz dizide durur (text[0..len)). Imlec bu
 * dizideki bir konumdur (cur). Araya karakter eklemek, sonrasini bir bayt saga
 * kaydirmaktir; dosya en fazla 6 KB oldugu icin bu kaydirma hissedilmez.
 * Satirlar ayri tutulmaz: satir = iki '\n' arasi. "Imlec kacinci satirda",
 * "satir nerede basliyor" sorulari dizi taranarak cevaplanir.
 *
 * Ekran (80 x 30):
 *   satir 1       baslik: dosya adi, [degisti], imlecin satiri / sutunu
 *   satir 2..29   metin (28 satir); top = ekrandaki ilk satirin dizideki yeri
 *   satir 30      kisayollar ya da son ileti
 * Dosya 28 satirdan uzunsa goruntu dikey kayar (top degisir); satir 80
 * sutundan uzunsa butun goruntu yatay kayar (left).
 *
 * Cizim: her tustan sonra baslik ve alt satir, gerekiyorsa metin satirlari
 * bastan yazilir (ekran silinmez, ustune yazilir: titreme olmaz). Her ekran
 * satiri "ESC[satir;1H" + 80 karakter olarak tek sys_write ile gider.
 *
 * Kaydetme dosyayi O_TRUNC ile acip tamponu yazar. Disk dolarsa dosya yarim
 * kalabilir; metin tamponda durdugu icin yer acip yeniden kaydedilebilir.
 */
#include "edit.h"
#include "errtext.h"
#include "fmt.h"
#include "syscall.h"

#define KEY_CTRL_Q      0x11
#define KEY_CTRL_S      0x13
#define CHAR_FIRST      0x20
#define CHAR_LAST       0x7E
#define CHAR_HIDDEN     '.'     /* gosterilemeyen bayt (tab, \r, ...) yerine */

#define ROW_TITLE       1u
#define ROW_TEXT        2u
#define ROW_STATUS      30u

#define SGR_TITLE       "\x1b[44;37m"   /* mavi zemin, beyaz yazi */
#define SGR_STATUS      "\x1b[47;30m"   /* beyaz zemin, siyah yazi */
#define SGR_RESET       "\x1b[0m"

#define DIRTY_NONE      0
#define DIRTY_LINE      1       /* yalnizca imlecin satiri */
#define DIRTY_ALL       2

#define NAME_SHOWN_MAX  40u
#define MSG_MAX         72u
#define HELP_TEXT       " Ctrl+S kaydet   Ctrl+Q cik   oklar  Home/End  PgUp/PgDn"

static char        text[EDIT_CAP];
static uint32_t    len;
static uint32_t    cur;         /* imlec: text icindeki konum (0..len) */
static uint32_t    top;         /* ekrandaki ilk satirin basladigi konum */
static uint32_t    left;        /* ekrandaki ilk sutun */
static uint32_t    goal;        /* yukari / asagi giderken korunan sutun */
static int         modified;
static int         dirty;
static const char *file_name;
static char        message[MSG_MAX + 1];

/* ---------------------------------------------------------------- tampon */

static uint32_t line_start(uint32_t pos)
{
    while (pos > 0 && text[pos - 1] != '\n') {
        pos--;
    }
    return pos;
}

static uint32_t line_end(uint32_t pos)
{
    while (pos < len && text[pos] != '\n') {
        pos++;
    }
    return pos;
}

/* [from, to) araligindaki satir sonu sayisi */
static uint32_t count_lines(uint32_t from, uint32_t to)
{
    uint32_t n = 0;

    for (uint32_t i = from; i < to; i++) {
        if (text[i] == '\n') {
            n++;
        }
    }
    return n;
}

static void set_message(const char *a, const char *b)
{
    strbuf_t sb;

    sb_init(&sb, message, MSG_MAX);
    sb_puts(&sb, a);
    sb_puts(&sb, b);
    message[sb.len] = '\0';
}

static int insert_char(char c)
{
    if (len >= EDIT_CAP) {
        set_message(" Dosya dolu: en fazla 6144 bayt", "");
        return 0;
    }
    for (uint32_t i = len; i > cur; i--) {
        text[i] = text[i - 1];
    }
    text[cur++] = c;
    len++;
    modified = 1;
    return 1;
}

static void delete_at(uint32_t pos)
{
    if (text[pos] == '\n') {
        dirty = DIRTY_ALL;              /* iki satir birlesiyor */
    }
    for (uint32_t i = pos; i + 1 < len; i++) {
        text[i] = text[i + 1];
    }
    len--;
    modified = 1;
}

/* ---------------------------------------------------------------- imlec */

static void move_up(void)
{
    uint32_t start = line_start(cur);
    uint32_t prev;
    uint32_t width;

    if (start == 0) {
        return;
    }
    prev = line_start(start - 1);
    width = start - 1 - prev;
    cur = prev + (goal < width ? goal : width);
}

static void move_down(void)
{
    uint32_t end = line_end(cur);
    uint32_t width;

    if (end == len) {
        return;
    }
    width = line_end(end + 1) - (end + 1);
    cur = end + 1 + (goal < width ? goal : width);
}

/* Imlec ekranda kalacak sekilde top ve left'i ayarlar. */
static void scroll_to_cursor(void)
{
    uint32_t start = line_start(cur);
    uint32_t col = cur - start;
    uint32_t rows;

    if (start < top) {
        top = start;
        dirty = DIRTY_ALL;
    }
    rows = count_lines(top, start);
    while (rows >= EDIT_TEXT_ROWS) {
        top = line_end(top) + 1;
        rows--;
        dirty = DIRTY_ALL;
    }
    while (col < left) {
        left -= EDIT_HSCROLL;
        dirty = DIRTY_ALL;
    }
    while (col >= left + EDIT_COLS) {
        left += EDIT_HSCROLL;
        dirty = DIRTY_ALL;
    }
}

/* ---------------------------------------------------------------- cizim */

static void put(const char *s, uint32_t n)
{
    (void)sys_write(1, s, n);
}

/* "ESC[row;colH" yazar; yazilan bayt sayisini dondurur. */
static uint32_t seq_goto(char *dst, uint32_t row, uint32_t col)
{
    strbuf_t sb;

    sb_init(&sb, dst, 12);
    sb_puts(&sb, "\x1b[");
    sb_u32(&sb, row);
    sb_putc(&sb, ';');
    sb_u32(&sb, col);
    sb_putc(&sb, 'H');
    return sb.len;
}

/* Ekranin row. satirina tam EDIT_COLS karakter yazar (kisa ise boslukla tamamlar). */
static void draw_row(uint32_t row, const char *sgr, const char *chars, uint32_t n)
{
    char     buf[12 + 10 + EDIT_COLS + 6];
    strbuf_t sb;

    sb_init(&sb, buf, sizeof buf);
    sb.len = seq_goto(buf, row, 1);
    sb_puts(&sb, sgr);
    for (uint32_t i = 0; i < EDIT_COLS; i++) {
        char c = i < n ? chars[i] : ' ';

        sb_putc(&sb, (c >= CHAR_FIRST && c <= CHAR_LAST) ? c : CHAR_HIDDEN);
    }
    if (*sgr != '\0') {
        sb_puts(&sb, SGR_RESET);
    }
    put(buf, sb.len);
}

/* pos'ta baslayan metin satirini ekranin row. satirina cizer. */
static void draw_text_line(uint32_t row, uint32_t pos, int exists)
{
    uint32_t end = exists ? line_end(pos) : pos;
    uint32_t width = end - pos;

    if (width > left) {
        draw_row(row, "", &text[pos + left], width - left);
    } else {
        draw_row(row, "", "", 0);
    }
}

static void draw_text(int only_cursor_line)
{
    uint32_t pos = top;
    int exists = 1;

    for (uint32_t r = 0; r < EDIT_TEXT_ROWS; r++) {
        uint32_t end = exists ? line_end(pos) : pos;

        if (!only_cursor_line || (exists && cur >= pos && cur <= end)) {
            draw_text_line(ROW_TEXT + r, pos, exists);
        }
        if (exists && end < len) {
            pos = end + 1;
        } else {
            exists = 0;                 /* dosyanin sonundan sonraki satirlar bos */
        }
    }
}

static void draw_bars(void)
{
    char     line[EDIT_COLS + 1];
    char     right[32];
    strbuf_t sb;
    uint32_t name_len = 0;
    uint32_t start = line_start(cur);

    /* baslik: solda ad ve durum, sagda konum */
    sb_init(&sb, right, sizeof right);
    sb_puts(&sb, "satir ");
    sb_u32(&sb, count_lines(0, cur) + 1);
    sb_putc(&sb, '/');
    sb_u32(&sb, count_lines(0, len) + 1);
    sb_puts(&sb, "  sutun ");
    sb_u32(&sb, cur - start + 1);
    sb_putc(&sb, ' ');
    {
        uint32_t right_len = sb.len;

        while (file_name[name_len] != '\0') {
            name_len++;
        }
        sb_init(&sb, line, EDIT_COLS);
        sb_puts(&sb, " edit: ");
        if (name_len > NAME_SHOWN_MAX) {        /* uzun yolun sonu gosterilir */
            sb_puts(&sb, "...");
            sb_puts(&sb, file_name + name_len - (NAME_SHOWN_MAX - 3));
        } else {
            sb_puts(&sb, file_name);
        }
        sb_puts(&sb, modified ? "  [degisti]" : "");
        while (sb.len < EDIT_COLS - right_len) {
            sb_putc(&sb, ' ');
        }
        for (uint32_t i = 0; i < right_len; i++) {
            sb_putc(&sb, right[i]);
        }
        draw_row(ROW_TITLE, SGR_TITLE, line, sb.len);
    }

    /* alt satir: ileti varsa o, yoksa kisayollar */
    {
        const char *s = message[0] != '\0' ? message : HELP_TEXT;
        uint32_t n = 0;

        while (s[n] != '\0') {
            n++;
        }
        draw_row(ROW_STATUS, SGR_STATUS, s, n);
    }
}

static void refresh(void)
{
    char     seq[12];
    uint32_t start;

    scroll_to_cursor();
    if (dirty != DIRTY_NONE) {
        draw_text(dirty == DIRTY_LINE);
    }
    draw_bars();
    dirty = DIRTY_NONE;
    start = line_start(cur);
    put(seq, seq_goto(seq, ROW_TEXT + count_lines(top, start), cur - start - left + 1));
}

/* ---------------------------------------------------------------- dosya */

static int load(const char *path)
{
    struct sys_stat st;
    int fd;
    int n;
    int r = sys_stat(path, &st);

    len = 0;
    if (r == -E_NOENT) {
        set_message(" Yeni dosya (ilk kayitta olusur)", "");
        return 0;
    }
    if (r < 0) {
        return r;
    }
    if (st.type == FS_TYPE_DIR) {
        return -E_ISDIR;
    }
    if (st.type != FS_TYPE_FILE) {
        return -E_INVAL;                /* aygit dosyasi duzenlenmez */
    }
    if (st.size > EDIT_CAP) {
        return -E_FBIG;
    }
    fd = sys_open(path, O_RDONLY);
    if (fd < 0) {
        return fd;
    }
    while (len < EDIT_CAP && (n = sys_read(fd, &text[len], EDIT_CAP - len)) > 0) {
        len += (uint32_t)n;
    }
    (void)sys_close(fd);
    return 0;
}

/* 0 ya da negatif hata kodu; sonucu alt satira yazar. */
static int save(void)
{
    char     num[12];
    uint32_t done = 0;
    int      r = 0;
    int      fd;

    if (len > 0 && text[len - 1] != '\n' && len < EDIT_CAP) {
        text[len++] = '\n';             /* metin dosyasi satir sonuyla biter */
        dirty = DIRTY_ALL;
    }
    fd = sys_open(file_name, O_WRONLY | O_CREAT | O_TRUNC);
    if (fd < 0) {
        r = fd;
    }
    while (r >= 0 && done < len) {
        r = sys_write(fd, &text[done], len - done);
        if (r == 0) {
            r = -E_NOSPC;
        } else if (r > 0) {
            done += (uint32_t)r;
        }
    }
    if (fd >= 0) {
        (void)sys_close(fd);
    }
    if (r < 0) {
        set_message(" KAYDEDILEMEDI: ", err_text(r));
        return r;
    }
    modified = 0;
    (void)fmt_u32(len, num);
    set_message(" Kaydedildi, bayt: ", num);
    return 0;
}

/* ---------------------------------------------------------------- tuslar */

/* handle_key donusleri */
#define KEY_CONTINUE    0
#define KEY_QUIT        1
#define KEY_EOF         (-1)    /* klavye "dosya sonu" verdi (yalnizca testlerde) */

static int ask_quit(void)
{
    uint8_t key;

    set_message(" Kaydedilmedi. Kaydedilsin mi?  e: evet   h: hayir   Esc: vazgec", "");
    refresh();
    for (;;) {
        if (sys_read(0, &key, 1) != 1) {
            return KEY_EOF;
        }
        if (key == 'e' || key == 'E') {
            return save() == 0 ? KEY_QUIT : KEY_CONTINUE;      /* kaydedilemezse editorde kal */
        }
        if (key == 'h' || key == 'H') {
            return KEY_QUIT;
        }
        if (key == KEY_ESC || key == KEY_CTRL_Q) {
            message[0] = '\0';
            return KEY_CONTINUE;
        }
    }
}

static int handle_key(uint8_t key)
{
    uint32_t start = line_start(cur);
    int keep_goal = 0;

    message[0] = '\0';
    switch (key) {
    case KEY_CTRL_Q:
        return modified ? ask_quit() : KEY_QUIT;
    case KEY_CTRL_S:
        (void)save();
        break;
    case KEY_LEFT:
        if (cur > 0) {
            cur--;
        }
        break;
    case KEY_RIGHT:
        if (cur < len) {
            cur++;
        }
        break;
    case KEY_HOME:
        cur = start;
        break;
    case KEY_END:
        cur = line_end(cur);
        break;
    case KEY_UP:
        move_up();
        keep_goal = 1;
        break;
    case KEY_DOWN:
        move_down();
        keep_goal = 1;
        break;
    case KEY_PGUP:
        for (uint32_t i = 0; i < EDIT_TEXT_ROWS - 1; i++) {
            move_up();
        }
        keep_goal = 1;
        break;
    case KEY_PGDN:
        for (uint32_t i = 0; i < EDIT_TEXT_ROWS - 1; i++) {
            move_down();
        }
        keep_goal = 1;
        break;
    case KEY_BACKSPACE:
        if (cur > 0) {
            cur--;
            dirty = DIRTY_LINE;
            delete_at(cur);
        }
        break;
    case KEY_DELETE:
        if (cur < len) {
            dirty = DIRTY_LINE;
            delete_at(cur);
        }
        break;
    case KEY_ENTER:
        if (insert_char('\n')) {
            dirty = DIRTY_ALL;
        }
        break;
    case KEY_TAB:
        do {
            if (!insert_char(' ')) {
                break;
            }
            dirty = DIRTY_LINE;
        } while ((cur - start) % EDIT_TAB != 0);
        break;
    default:
        if (key >= CHAR_FIRST && key <= CHAR_LAST && insert_char((char)key)) {
            dirty = DIRTY_LINE;
        }
        break;
    }
    if (!keep_goal) {
        goal = cur - line_start(cur);
    }
    return KEY_CONTINUE;
}

int edit_main(const char *path)
{
    uint8_t key;
    int r;

    message[0] = '\0';
    r = load(path);
    if (r < 0) {
        return r;
    }
    file_name = path;
    cur = 0;
    top = 0;
    left = 0;
    goal = 0;
    modified = 0;
    dirty = DIRTY_ALL;
    put("\x1b[0m\x1b[2J", 8);
    for (;;) {
        refresh();
        r = sys_read(0, &key, 1) == 1 ? handle_key(key) : KEY_EOF;
        if (r == KEY_EOF) {
            return 0;                   /* ekrana dokunmadan don: testler son goruntuye bakar */
        }
        if (r == KEY_QUIT) {
            break;
        }
    }
    put("\x1b[0m\x1b[2J\x1b[H", 11);
    return 0;
}
