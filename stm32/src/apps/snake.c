/*
 * snake.c — yilan oyunu (ayricaliksiz uygulama; yalnizca sistem cagrilari)
 *
 * Metin modunda calisir: her oyun hucresi yan yana iki karakterdir. Hucreler
 * yazi rengi = arka plan rengi olacak sekilde basilir; ekranda duz renkli kare
 * gorunur, karakterin kendisi ("oo", "##") yalnizca testlerde ise yarar.
 *
 * Zamanlama: sys_poll(0, kalan_sure). Tus gelirse yon degisir, sure dolarsa
 * yilan bir adim atar. Boylece oyun tus beklerken islemciyi mesgul etmez.
 *
 * Ekran yalnizca degisen hucrelerde guncellenir (yeni bas, eski bas, bosalan
 * kuyruk, yem, skor): adim basina ~60 bayt.
 */
#include "snake.h"
#include "fmt.h"
#include "syscall.h"

#define ESC             "\x1b"
#define KEY_CTRL_C      0x03
#define KEY_CTRL_Q      0x11
#define ROW_HEAD        1u
#define ROW_BOX         2u      /* cercevenin ust satiri */
#define ROW_MSG         30u
#define COL_FIELD       3u      /* alanin ilk sutunu (cerceve 2 sutun kalin) */
#define ROW_FIELD       3u
#define COL_SCORE       16u
#define SCREEN_COLS     80u
#define PAUSE_POLL_MS   1000u
#define SEED_FALLBACK   0x2545F491u     /* xorshift 0 durumunda takilir */

/* hucre gorunumleri: SGR kodu + iki karakter */
#define LOOK_EMPTY      ESC "[0m  "
#define LOOK_BODY       ESC "[32;42moo"
#define LOOK_HEAD       ESC "[33;43mOO"
#define LOOK_FOOD       ESC "[31;41m**"
#define LOOK_DEAD       ESC "[35;45mXX"
#define SGR_WALL        ESC "[34;44m"

static snake_t game;            /* ~3 KB: yiginda degil */

/* ---------------------------------------------------------------- oyun mantigi */

static uint32_t rnd(snake_t *s)
{
    uint32_t x = s->rng;

    x ^= x << 13;
    x ^= x >> 17;
    x ^= x << 5;
    s->rng = x;
    return x;
}

/* Yemi bos hucrelerden rastgele birine koyar. En az bir bos hucre olmalidir. */
static void place_food(snake_t *s)
{
    uint32_t k = rnd(s) % (SNAKE_CELLS - s->len);

    for (uint32_t i = 0; i < SNAKE_CELLS; i++) {
        if (!s->used[i]) {
            if (k == 0) {
                s->food = (uint16_t)i;
                return;
            }
            k--;
        }
    }
}

void snake_init(snake_t *s, uint32_t seed)
{
    uint32_t y = SNAKE_H / 2u;
    uint32_t x0 = SNAKE_W / 2u - (SNAKE_START_LEN - 1u);

    for (uint32_t i = 0; i < SNAKE_CELLS; i++) {
        s->used[i] = 0;
        s->body[i] = 0;
    }
    for (uint32_t i = 0; i < SNAKE_START_LEN; i++) {
        uint32_t cell = y * SNAKE_W + x0 + i;

        s->body[i] = (uint16_t)cell;
        s->used[cell] = 1;
    }
    s->head = SNAKE_START_LEN - 1u;
    s->len = SNAKE_START_LEN;
    s->dir = SNAKE_RIGHT;
    s->moved = SNAKE_RIGHT;
    s->erased = SNAKE_NONE;
    s->score = 0;
    s->rng = seed != 0 ? seed : SEED_FALLBACK;
    place_food(s);
}

int snake_turn(snake_t *s, uint32_t dir)
{
    if (dir > SNAKE_LEFT || dir == (s->moved ^ 2u)) {
        return 0;
    }
    s->dir = (uint8_t)dir;
    return 1;
}

uint16_t snake_head(const snake_t *s)
{
    return s->body[s->head];
}

uint32_t snake_period(uint32_t score)
{
    uint32_t cut = score * SNAKE_PERIOD_STEP;

    return cut >= SNAKE_PERIOD_MS - SNAKE_PERIOD_MIN ? SNAKE_PERIOD_MIN : SNAKE_PERIOD_MS - cut;
}

int snake_step(snake_t *s)
{
    uint32_t x = snake_head(s) % SNAKE_W;
    uint32_t y = snake_head(s) / SNAKE_W;
    uint32_t tail = s->body[(s->head + SNAKE_CELLS - (s->len - 1u)) % SNAKE_CELLS];
    uint32_t cell;
    int      eat;

    s->erased = SNAKE_NONE;
    switch (s->dir) {
    case SNAKE_UP:
        if (y == 0) {
            return SNAKE_DEAD;
        }
        y--;
        break;
    case SNAKE_DOWN:
        if (y == SNAKE_H - 1u) {
            return SNAKE_DEAD;
        }
        y++;
        break;
    case SNAKE_LEFT:
        if (x == 0) {
            return SNAKE_DEAD;
        }
        x--;
        break;
    default:
        if (x == SNAKE_W - 1u) {
            return SNAKE_DEAD;
        }
        x++;
        break;
    }
    cell = y * SNAKE_W + x;
    eat = cell == s->food;
    /* Kuyruk bu adimda cekilecegi icin (yem yenmiyorsa) onun hucresine girilebilir. */
    if (s->used[cell] && (eat || cell != tail)) {
        return SNAKE_DEAD;
    }
    if (!eat) {
        s->used[tail] = 0;
        s->erased = (uint16_t)tail;
    }
    s->moved = s->dir;
    s->head = (s->head + 1u) % SNAKE_CELLS;
    s->body[s->head] = (uint16_t)cell;
    s->used[cell] = 1;
    if (!eat) {
        return SNAKE_MOVE;
    }
    s->len++;
    s->score++;
    if (s->len == SNAKE_CELLS) {
        s->food = SNAKE_NONE;
        return SNAKE_WIN;
    }
    place_food(s);
    return SNAKE_EAT;
}

/* ---------------------------------------------------------------- ekran */

static uint32_t put_str(char *buf, const char *s)
{
    uint32_t n = 0;

    while (s[n] != '\0') {
        buf[n] = s[n];
        n++;
    }
    return n;
}

/* buf'a "ESC[satir;sutunH" yazar. */
static uint32_t put_goto(char *buf, uint32_t row, uint32_t col)
{
    uint32_t n = put_str(buf, ESC "[");

    n += fmt_u32(row, buf + n);
    buf[n++] = ';';
    n += fmt_u32(col, buf + n);
    buf[n++] = 'H';
    return n;
}

static void draw_at(uint32_t row, uint32_t col, const char *text)
{
    char     buf[96];
    uint32_t n = put_goto(buf, row, col);

    n += put_str(buf + n, text);
    n += put_str(buf + n, ESC "[0m");
    (void)sys_write(1, buf, n);
}

static void draw_cell(uint32_t cell, const char *look)
{
    draw_at(ROW_FIELD + cell / SNAKE_W, COL_FIELD + 2u * (cell % SNAKE_W), look);
}

static void draw_score(const snake_t *s)
{
    char     buf[16];
    uint32_t n = fmt_u32(s->score, buf);

    buf[n] = '\0';
    draw_at(ROW_HEAD, COL_SCORE, buf);
}

static void draw_msg(const char *text)
{
    char     buf[24];
    uint32_t n = put_goto(buf, ROW_MSG, 1);

    n += put_str(buf + n, ESC "[2K");
    (void)sys_write(1, buf, n);
    draw_at(ROW_MSG, 2, text);
}

static void draw_all(const snake_t *s)
{
    static const char head[] = ESC "[0m" ESC "[2J" ESC "[?25l" ESC "[1;2H" ESC "[33msnake" ESC "[0m"
                               "   skor:        oklar: yon   p: duraklat   q: cikis";
    char line[SCREEN_COLS + 1u];

    (void)sys_write(1, head, sizeof head - 1);
    for (uint32_t i = 0; i < SCREEN_COLS; i++) {
        line[i] = '#';
    }
    line[SCREEN_COLS] = '\0';
    draw_at(ROW_BOX, 1, SGR_WALL);
    (void)sys_write(1, SGR_WALL, sizeof SGR_WALL - 1);
    (void)sys_write(1, line, SCREEN_COLS);
    for (uint32_t y = 0; y < SNAKE_H; y++) {
        draw_at(ROW_FIELD + y, 1, SGR_WALL "##");
        draw_at(ROW_FIELD + y, COL_FIELD + 2u * SNAKE_W, SGR_WALL "##");
    }
    draw_at(ROW_FIELD + SNAKE_H, 1, SGR_WALL);
    (void)sys_write(1, SGR_WALL, sizeof SGR_WALL - 1);
    (void)sys_write(1, line, SCREEN_COLS);
    (void)sys_write(1, ESC "[0m", 4);
    for (uint32_t i = 0; i < s->len; i++) {
        uint32_t cell = s->body[(s->head + SNAKE_CELLS - i) % SNAKE_CELLS];

        draw_cell(cell, i == 0 ? LOOK_HEAD : LOOK_BODY);
    }
    draw_cell(s->food, LOOK_FOOD);
    draw_score(s);
}

/* ---------------------------------------------------------------- oyun dongusu */

static int is_quit(uint8_t key)
{
    return key == 'q' || key == 'Q' || key == KEY_ESC || key == KEY_CTRL_C || key == KEY_CTRL_Q;
}

static void turn_key(uint8_t key)
{
    switch (key) {
    case KEY_UP:    case 'w': case 'W': (void)snake_turn(&game, SNAKE_UP);    break;
    case KEY_RIGHT: case 'd': case 'D': (void)snake_turn(&game, SNAKE_RIGHT); break;
    case KEY_DOWN:  case 's': case 'S': (void)snake_turn(&game, SNAKE_DOWN);  break;
    case KEY_LEFT:  case 'a': case 'A': (void)snake_turn(&game, SNAKE_LEFT);  break;
    default:
        break;
    }
}

int snake_main(void)
{
    static const char leave_seq[] = ESC "[0m" ESC "[2J" ESC "[H" ESC "[?25h";
    uint32_t next;
    uint8_t  key;
    int      paused = 0;
    int      over = 0;

    (void)sys_tty_mode(TTY_MODE_RAW);
    snake_init(&game, sys_uptime_ms());
    draw_all(&game);
    next = sys_uptime_ms() + snake_period(0);
    for (;;) {
        uint32_t now = sys_uptime_ms();
        uint32_t wait = (int32_t)(next - now) > 0 ? next - now : 0;
        uint16_t old_head;
        int      ev;

        if (over || paused) {
            wait = PAUSE_POLL_MS;       /* yalnizca tus beklenir */
        }
        if ((wait > 0 || over || paused) && sys_poll(0, wait) > 0) {
            if (sys_read(0, &key, 1) != 1 || is_quit(key)) {
                break;
            }
            if (over) {
                if (key == 'r' || key == 'R') {
                    over = 0;
                    snake_init(&game, sys_uptime_ms() ^ game.rng);
                    draw_all(&game);
                    next = sys_uptime_ms() + snake_period(0);
                }
            } else if (key == 'p' || key == 'P') {
                paused = !paused;
                draw_msg(paused ? "duraklatildi   p: devam" : "");
                next = sys_uptime_ms() + snake_period(game.score);
            } else if (!paused) {
                turn_key(key);
            }
            continue;
        }
        if (over || paused) {
            continue;
        }
        old_head = snake_head(&game);
        ev = snake_step(&game);
        if (ev == SNAKE_DEAD) {
            over = 1;
            draw_cell(old_head, LOOK_DEAD);
            draw_msg("OYUN BITTI   r: yeniden   q: cikis");
            continue;
        }
        if (game.erased != SNAKE_NONE && game.erased != snake_head(&game)) {
            draw_cell(game.erased, LOOK_EMPTY);
        }
        draw_cell(old_head, LOOK_BODY);
        draw_cell(snake_head(&game), LOOK_HEAD);
        if (ev == SNAKE_EAT) {
            draw_cell(game.food, LOOK_FOOD);
            draw_score(&game);
        } else if (ev == SNAKE_WIN) {
            over = 1;
            draw_score(&game);
            draw_msg("KAZANDIN: alan doldu   r: yeniden   q: cikis");
            continue;
        }
        next += snake_period(game.score);
        if ((int32_t)(next - sys_uptime_ms()) < 0) {
            next = sys_uptime_ms();     /* geride kalindiysa (duraklama gibi) birikmis adim atilmaz */
        }
    }
    (void)sys_write(1, leave_seq, sizeof leave_seq - 1);
    return 0;
}
