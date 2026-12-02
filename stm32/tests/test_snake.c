/*
 * test_snake.c — yilan oyununun ve ekran koruyucunun PC testleri
 *
 * 1) Oyun mantigi (snake_init / snake_turn / snake_step): elle kurulan durumlar
 *    ve bagimsiz, liste tabanli bir modelle karsilastirilan rastgele oyunlar.
 * 2) snake_main: gercek ANSI konsoluyla calistirilir. K_WAIT "tusu" bir zaman
 *    asimidir (= bir adim). Her zaman asiminda ekran, testin kendi yuruttugu
 *    ikiz oyundan beklenen goruntuyle hucre hucre karsilastirilir.
 * 3) Ekran koruyucu: cube_saver ve shell isteminde 60 sn bekleme.
 *
 * Calistirma: stm32 klasorunde "make test".
 */
#include <stdlib.h>
#include "host_env.h"
#include "cube.h"
#include "snake.h"

#define FIELD_ROW   2           /* scr[] icinde alanin ilk satiri (0'dan) */
#define FIELD_COL   2
#define MSG_ROW     29
#define NL          "\n"
#define CELL(x, y)  ((uint16_t)((y) * SNAKE_W + (x)))

/* ---------------------------------------------------------------- yardimcilar */

static uint32_t used_count(const snake_t *s)
{
    uint32_t n = 0;

    for (uint32_t i = 0; i < SNAKE_CELLS; i++) {
        n += s->used[i] != 0;
    }
    return n;
}

static uint16_t body_at(const snake_t *s, uint32_t i)      /* 0 = bas */
{
    return s->body[(s->head + SNAKE_CELLS - i) % SNAKE_CELLS];
}

/* Degismezler: govde hucreleri farkli, komsu, used ile uyumlu; yem bos hucrede. */
static int sane(const snake_t *s)
{
    static uint8_t seen[SNAKE_CELLS];

    memset(seen, 0, sizeof seen);
    if (s->len < SNAKE_START_LEN || s->len > SNAKE_CELLS || used_count(s) != s->len) {
        return 0;
    }
    for (uint32_t i = 0; i < s->len; i++) {
        uint16_t c = body_at(s, i);

        if (c >= SNAKE_CELLS || seen[c] || !s->used[c]) {
            return 0;
        }
        seen[c] = 1;
        if (i > 0) {
            uint16_t p = body_at(s, i - 1);
            int dx = (int)(c % SNAKE_W) - (int)(p % SNAKE_W);
            int dy = (int)(c / SNAKE_W) - (int)(p / SNAKE_W);

            if (dx * dx + dy * dy != 1) {
                return 0;
            }
        }
    }
    if (s->len == SNAKE_CELLS) {
        return s->food == SNAKE_NONE;
    }
    return s->food < SNAKE_CELLS && !s->used[s->food];
}

static uint32_t lcg_state;
static uint32_t lcg(void)
{
    lcg_state = lcg_state * 1664525u + 1013904223u;
    return lcg_state >> 8;
}

/* ---------------------------------------------------------------- mantik */

static void test_init(void)
{
    static snake_t s, t;

    printf("snake: baslangic\n");
    snake_init(&s, 12345);
    CHECK(s.len == 3 && s.score == 0 && s.dir == SNAKE_RIGHT && sane(&s));
    CHECK(snake_head(&s) == CELL(19, 13) && body_at(&s, 1) == CELL(18, 13) && body_at(&s, 2) == CELL(17, 13));
    snake_init(&t, 12345);
    CHECK(t.food == s.food);                            /* ayni tohum ayni oyun */
    {
        uint32_t differ = 0;

        for (uint32_t seed = 1; seed <= 200; seed++) {
            snake_init(&t, seed);
            CHECK(sane(&t));
            differ += t.food != s.food;
        }
        CHECK(differ > 150);                            /* yem gercekten tohuma bagli */
    }
    snake_init(&t, 0);                                  /* 0 tohumu da calisir (xorshift takilmaz) */
    CHECK(sane(&t) && t.rng != 0);
    s.food = CELL(0, 0);
    CHECK(snake_step(&s) == SNAKE_MOVE && s.rng != 0);
}

static void test_turn(void)
{
    static snake_t s;

    printf("snake: yon degistirme\n");
    snake_init(&s, 1);
    s.food = CELL(0, 0);
    CHECK(snake_turn(&s, SNAKE_LEFT) == 0 && s.dir == SNAKE_RIGHT);     /* geri donulmez */
    CHECK(snake_turn(&s, 4) == 0 && snake_turn(&s, 99) == 0);
    CHECK(snake_turn(&s, SNAKE_RIGHT) == 1);
    CHECK(snake_turn(&s, SNAKE_UP) == 1 && s.dir == SNAKE_UP);
    /* Bir adim icinde iki tus: yukari, sonra sol. Sol, son ATILAN adimin (sag) tersi: reddedilir.
     * (Kabul edilseydi yilan tek adimda kendi boynuna donerdi.) */
    CHECK(snake_turn(&s, SNAKE_LEFT) == 0 && s.dir == SNAKE_UP);
    CHECK(snake_turn(&s, SNAKE_DOWN) == 1 && s.dir == SNAKE_DOWN);      /* henuz adim atilmadi: olur */
    CHECK(snake_turn(&s, SNAKE_UP) == 1);
    CHECK(snake_step(&s) == SNAKE_MOVE && snake_head(&s) == CELL(19, 12));
    CHECK(snake_turn(&s, SNAKE_DOWN) == 0);                             /* artik yukari gidiyor */
    CHECK(snake_turn(&s, SNAKE_LEFT) == 1);
    CHECK(snake_step(&s) == SNAKE_MOVE && snake_head(&s) == CELL(18, 12) && sane(&s));
}

static void test_step(void)
{
    static snake_t s, before;
    static const struct { uint32_t dir, turns; } walls[] = {
        { SNAKE_RIGHT, 0 }, { SNAKE_UP, 1 }, { SNAKE_DOWN, 1 }, { SNAKE_LEFT, 2 },
    };

    printf("snake: adim, yem, carpma\n");
    snake_init(&s, 7);
    s.food = CELL(0, 0);
    CHECK(snake_step(&s) == SNAKE_MOVE && snake_head(&s) == CELL(20, 13) && s.len == 3);
    CHECK(s.erased == CELL(17, 13) && !s.used[CELL(17, 13)] && sane(&s));

    /* yem: uzar, kuyruk yerinde kalir, yeni yem bos bir hucrede */
    s.food = CELL(21, 13);
    CHECK(snake_step(&s) == SNAKE_EAT && s.len == 4 && s.score == 1 && s.erased == SNAKE_NONE);
    CHECK(snake_head(&s) == CELL(21, 13) && body_at(&s, 3) == CELL(18, 13) && sane(&s));

    /* Kuyruk kurali. Boy 4: asagi, sol, yukari -> kuyrugun bosalttigi hucreye girilir (olur). */
    s.food = CELL(0, 0);
    CHECK(snake_turn(&s, SNAKE_DOWN) && snake_step(&s) == SNAKE_MOVE);
    CHECK(snake_turn(&s, SNAKE_LEFT) && snake_step(&s) == SNAKE_MOVE);
    CHECK(snake_turn(&s, SNAKE_UP) && snake_step(&s) == SNAKE_MOVE && sane(&s));
    CHECK(snake_head(&s) == CELL(20, 13) && s.len == 4);
    /* Boy 5: ayni hareket govdeye carpar; durum degismez */
    snake_init(&s, 7);
    s.food = CELL(20, 13);
    CHECK(snake_step(&s) == SNAKE_EAT);
    s.food = CELL(21, 13);
    CHECK(snake_step(&s) == SNAKE_EAT && s.len == 5);
    s.food = CELL(0, 0);
    CHECK(snake_turn(&s, SNAKE_DOWN) && snake_step(&s) == SNAKE_MOVE);
    CHECK(snake_turn(&s, SNAKE_LEFT) && snake_step(&s) == SNAKE_MOVE);
    CHECK(snake_turn(&s, SNAKE_UP));
    before = s;
    CHECK(snake_step(&s) == SNAKE_DEAD);
    before.erased = SNAKE_NONE;
    CHECK(memcmp(&s, &before, sizeof s) == 0);
    /* Kuyruk hucresinde YEM varsa (olamaz ama) kuyruk cekilmez: carpma sayilir */
    snake_init(&s, 7);
    s.food = CELL(20, 13);
    CHECK(snake_step(&s) == SNAKE_EAT && s.len == 4);
    s.food = CELL(0, 0);
    CHECK(snake_turn(&s, SNAKE_DOWN) && snake_step(&s) == SNAKE_MOVE);
    CHECK(snake_turn(&s, SNAKE_LEFT) && snake_step(&s) == SNAKE_MOVE);
    CHECK(snake_turn(&s, SNAKE_UP));
    s.food = CELL(19, 13);                              /* kuyrugun hucresi */
    CHECK(snake_step(&s) == SNAKE_DEAD);

    /* dort duvar: son hucreye kadar gider, bir sonraki adimda olur */
    for (uint32_t i = 0; i < 4; i++) {
        uint32_t steps = 0;
        int ev;

        snake_init(&s, 7);
        s.food = SNAKE_NONE - 1;                        /* hicbir hucre degil: yem yenmez */
        if (walls[i].turns == 2) {                      /* sola: once yukari, sonra sol */
            CHECK(snake_turn(&s, SNAKE_UP) && snake_step(&s) == SNAKE_MOVE);
        }
        if (walls[i].turns > 0) {
            CHECK(snake_turn(&s, walls[i].dir));
        }
        while ((ev = snake_step(&s)) == SNAKE_MOVE) {
            steps++;
        }
        before = s;
        CHECK(ev == SNAKE_DEAD && snake_step(&s) == SNAKE_DEAD && memcmp(&s, &before, sizeof s) == 0);
        switch (walls[i].dir) {
        case SNAKE_RIGHT: CHECK(steps == SNAKE_W - 1 - 19 && snake_head(&s) % SNAKE_W == SNAKE_W - 1); break;
        case SNAKE_LEFT:  CHECK(steps == 19 && snake_head(&s) % SNAKE_W == 0); break;
        case SNAKE_UP:    CHECK(steps == 13 && snake_head(&s) / SNAKE_W == 0); break;
        default:          CHECK(steps == SNAKE_H - 1 - 13 && snake_head(&s) / SNAKE_W == SNAKE_H - 1); break;
        }
    }

    CHECK(snake_period(0) == 150 && snake_period(1) == 147 && snake_period(29) == 63);
    CHECK(snake_period(30) == 60 && snake_period(31) == 60 && snake_period(0xFFFFFFFFu) == 60);
}

/* Yilan butun alani kaplayan kivrimli yolun ilk n hucresinde; bas yolun n-1. hucresi. */
static uint16_t path_cell(uint32_t k)
{
    uint32_t y = k / SNAKE_W;
    uint32_t x = k % SNAKE_W;

    return CELL((y & 1u) ? SNAKE_W - 1 - x : x, y);
}

static void fill_path(snake_t *s, uint32_t n)
{
    snake_init(s, 3);
    memset(s->used, 0, sizeof s->used);
    for (uint32_t k = 0; k < n; k++) {
        s->body[k] = path_cell(k);
        s->used[path_cell(k)] = 1;
    }
    s->head = n - 1;
    s->len = n;
    s->dir = SNAKE_LEFT;                /* son satir (25, tek) saga -> sola gider */
    s->moved = SNAKE_LEFT;
    s->food = path_cell(n);
}

static void test_full(void)
{
    static snake_t s;

    printf("snake: dolu alan\n");
    /* iki bos hucre: yem yenir, yeni yem kalan tek hucreye konmak zorunda */
    for (uint32_t seed = 1; seed <= 50; seed++) {
        fill_path(&s, SNAKE_CELLS - 2);
        s.rng = seed * 2654435761u;
        CHECK(sane(&s));
        CHECK(snake_step(&s) == SNAKE_EAT && s.food == path_cell(SNAKE_CELLS - 1) && sane(&s));
        CHECK(snake_step(&s) == SNAKE_WIN && s.len == SNAKE_CELLS && s.food == SNAKE_NONE && sane(&s));
        CHECK(snake_step(&s) == SNAKE_DEAD);            /* duvar */
    }
    /* Yem dagilimi: 5 bos hucrenin her biri secilebilmeli, dolu hucre hic secilmemeli */
    {
        uint32_t hits[5] = { 0 };

        for (uint32_t seed = 1; seed <= 400; seed++) {
            fill_path(&s, SNAKE_CELLS - 6);
            s.rng = seed * 2654435761u;
            CHECK(snake_step(&s) == SNAKE_EAT && sane(&s));
            for (uint32_t k = 0; k < 5; k++) {
                hits[k] += s.food == path_cell(SNAKE_CELLS - 5 + k);
            }
        }
        CHECK(hits[0] + hits[1] + hits[2] + hits[3] + hits[4] == 400);
        for (uint32_t k = 0; k < 5; k++) {
            CHECK(hits[k] > 40);
        }
    }
}

/* Bagimsiz model: govde duz bir liste (0 = bas), carpma listeyi tarayarak bulunur. */
static uint16_t m_body[SNAKE_CELLS];
static uint32_t m_len;

static int m_step(uint32_t dir, uint16_t food)
{
    int x = m_body[0] % SNAKE_W;
    int y = m_body[0] / SNAKE_W;
    uint16_t c;
    uint32_t keep;

    x += dir == SNAKE_RIGHT ? 1 : dir == SNAKE_LEFT ? -1 : 0;
    y += dir == SNAKE_DOWN ? 1 : dir == SNAKE_UP ? -1 : 0;
    if (x < 0 || y < 0 || x >= (int)SNAKE_W || y >= (int)SNAKE_H) {
        return SNAKE_DEAD;
    }
    c = CELL(x, y);
    keep = c == food ? m_len : m_len - 1;       /* yem yoksa son halka cekilir */
    for (uint32_t i = 0; i < keep; i++) {
        if (m_body[i] == c) {
            return SNAKE_DEAD;
        }
    }
    memmove(m_body + 1, m_body, keep * sizeof m_body[0]);
    m_body[0] = c;
    m_len = keep + 1;
    return c == food ? (m_len == SNAKE_CELLS ? SNAKE_WIN : SNAKE_EAT) : SNAKE_MOVE;
}

static void test_random(void)
{
    static snake_t s;
    uint32_t eats = 0, deaths = 0, steps = 0, bad = 0, longest = 0;

    printf("snake: rastgele oyunlar (bagimsiz modelle)\n");
    lcg_state = 2026;
    for (uint32_t g = 0; g < 400; g++) {
        snake_init(&s, g + 1);
        m_len = s.len;
        for (uint32_t i = 0; i < s.len; i++) {
            m_body[i] = body_at(&s, i);
        }
        for (uint32_t n = 0; n < 4000; n++) {
            uint32_t r = lcg() % 10;
            uint16_t food = s.food;
            uint32_t dir;
            int ev, want;

            if (r < 6) {                        /* cogu zaman yeme dogru don */
                int hx = snake_head(&s) % SNAKE_W, hy = snake_head(&s) / SNAKE_W;
                int fx = food % SNAKE_W, fy = food / SNAKE_W;

                if (fx != hx && (lcg() & 1u)) {
                    (void)snake_turn(&s, fx > hx ? SNAKE_RIGHT : SNAKE_LEFT);
                } else if (fy != hy) {
                    (void)snake_turn(&s, fy > hy ? SNAKE_DOWN : SNAKE_UP);
                }
            } else if (r < 8) {
                (void)snake_turn(&s, lcg() % 4);
            }
            dir = s.dir;
            ev = snake_step(&s);
            want = m_step(dir, food);
            steps++;
            bad += ev != want || !sane(&s) || s.len != m_len;
            for (uint32_t i = 0; i < m_len && bad == 0; i++) {
                bad += body_at(&s, i) != m_body[i];
            }
            eats += ev == SNAKE_EAT;
            if (s.len > longest) {
                longest = s.len;
            }
            if (ev == SNAKE_DEAD || ev == SNAKE_WIN) {
                deaths++;
                break;
            }
        }
    }
    CHECK(bad == 0);
    CHECK(eats > 500 && deaths > 300 && longest >= 8);         /* test gercekten oynadi */
    printf("  %u adim, %u yem, %u olum, en uzun %u\n", (unsigned)steps, (unsigned)eats, (unsigned)deaths, (unsigned)longest);
}

/* ---------------------------------------------------------------- snake_main */

/* Ikiz oyun: betikteki karakterler snake_main'in yapmasi gerekeni yapar. */
static snake_t twin;
static int     tw_over, tw_paused, tw_dead_cell;
static uint32_t tw_eats, tw_deaths, tw_restarts;

static void twin_start(uint32_t ms)
{
    snake_init(&twin, ms);
    tw_over = 0;
    tw_paused = 0;
    tw_dead_cell = -1;
}

/* ms: karakter islenirken saatin degeri */
static void twin_feed(char ch, uint32_t ms)
{
    uint8_t c = (uint8_t)ch;

    if (ch == K_WAIT[0]) {
        if (!tw_over && !tw_paused) {
            uint16_t old = snake_head(&twin);
            int ev = snake_step(&twin);

            if (ev == SNAKE_DEAD) {
                tw_over = 1;
                tw_dead_cell = old;
                tw_deaths++;
            }
            tw_eats += ev == SNAKE_EAT;
        }
        return;
    }
    if (tw_over) {
        if (c == 'r' || c == 'R') {
            twin_start(ms ^ twin.rng);
            tw_restarts++;
        }
        return;
    }
    if (c == 'p' || c == 'P') {
        tw_paused = !tw_paused;
        return;
    }
    if (tw_paused) {
        return;
    }
    switch (c) {
    case 0x80: case 'w': case 'W': (void)snake_turn(&twin, SNAKE_UP);    break;
    case 0x83: case 'd': case 'D': (void)snake_turn(&twin, SNAKE_RIGHT); break;
    case 0x81: case 's': case 'S': (void)snake_turn(&twin, SNAKE_DOWN);  break;
    case 0x82: case 'a': case 'A': (void)snake_turn(&twin, SNAKE_LEFT);  break;
    default: break;
    }
}

static const char *sc_done;             /* betikte ikize verilmis son karakterin sonrasi */
static uint32_t    sc_ms;               /* son zaman asimindan sonraki saat */
static uint32_t    sc_bad_cells, sc_bad_frame, sc_bad_time, sc_bad_text, sc_waits;

static int row_has(int y, const char *text)
{
    char line[CON_COLS + 1];

    memcpy(line, scr[y], CON_COLS);
    line[CON_COLS] = '\0';
    return strstr(line, text) != 0;
}

/* Ekrani ikizden beklenen goruntuyle karsilastirir. */
static void check_screen(void)
{
    char line[CON_COLS + 1];
    const char *p;

    for (uint32_t c = 0; c < SNAKE_CELLS; c++) {
        const char *want = "  ";
        const char *got = &scr[FIELD_ROW + c / SNAKE_W][FIELD_COL + 2 * (c % SNAKE_W)];

        if ((int)c == tw_dead_cell) {
            want = "XX";
        } else if (c == snake_head(&twin)) {
            want = "OO";
        } else if (twin.used[c]) {
            want = "oo";
        } else if (c == twin.food) {
            want = "**";
        }
        sc_bad_cells += got[0] != want[0] || got[1] != want[1];
    }
    for (int x = 0; x < CON_COLS; x++) {                /* cerceve */
        sc_bad_frame += scr[1][x] != '#' || scr[FIELD_ROW + SNAKE_H][x] != '#';
    }
    for (uint32_t y = 0; y < SNAKE_H; y++) {
        const char *r = scr[FIELD_ROW + y];

        sc_bad_frame += r[0] != '#' || r[1] != '#' || r[78] != '#' || r[79] != '#';
    }
    memcpy(line, scr[0], CON_COLS);
    line[CON_COLS] = '\0';
    p = strstr(line, "skor: ");
    sc_bad_text += p == 0 || (uint32_t)atoi(p + 6) != twin.score || strstr(line, "snake") == 0;
    sc_bad_text += row_has(MSG_ROW, "OYUN BITTI") != (tw_over != 0);
    sc_bad_text += row_has(MSG_ROW, "duraklatildi") != (tw_paused != 0);
}

static void wait_hook(void)
{
    uint32_t expect;

    while (sc_done < keys - 1) {                        /* keys - 1: bu zaman asiminin kendisi */
        twin_feed(*sc_done++, sc_ms);
    }
    expect = tw_over || tw_paused ? 1000u : snake_period(twin.score);
    sc_bad_time += host_ms - sc_ms != expect;
    sc_ms = host_ms;
    sc_waits++;
    check_screen();
}

static int run_snake(const char *script, uint32_t start_ms)
{
    int r;

    boot();
    cap_reset();
    console_init(&con, &scr_ops);
    host_ms = start_ms;
    sc_ms = start_ms;
    sc_done = script;
    twin_start(start_ms);
    on_wait = wait_hook;
    keys = script;
    r = snake_main();
    on_wait = 0;
    return r;
}

static void test_main_basic(void)
{
    static const char *const quit_keys[] = { "q", "Q", K_ESC, K_CTRLC, K_CTRLQ, "" };

    printf("snake: ana dongu\n");
    sc_bad_cells = sc_bad_frame = sc_bad_time = sc_bad_text = sc_waits = 0;

    /* acilis goruntusu + 3 adim saga + yukari donus + 2 adim */
    CHECK(run_snake(K_WAIT K_WAIT K_WAIT K_UP K_WAIT K_WAIT K_WAIT "q", 5000) == 0);
    CHECK(sc_waits == 6 && sc_bad_cells == 0 && sc_bad_frame == 0 && sc_bad_time == 0 && sc_bad_text == 0);
    CHECK(snake_head(&twin) == CELL(22, 11));           /* ikiz gercekten yurudu: 3 sag, 2 yukari */
    CHECK(host_ms == 5000 + 6 * 150);
    CHECK(says("\x1b[?25l") && says("\x1b[?25h") && says("\x1b[32;42moo") && says("\x1b[31;41m**"));
    CHECK(strcmp(cur_row(), "") == 0 && cur_x == 0 && cur_y == 0 && n_bad == 0);       /* cikista ekran temiz */
    CHECK(tty_mode == TTY_MODE_RAW);

    /* duvara kadar git: 18 adim + olum; sonra tuslar yilani oynatmaz; r yeniden baslatir */
    {
        static char k[128];
        uint32_t n = 0;

        for (uint32_t i = 0; i < 19; i++) {
            k[n++] = K_WAIT[0];
        }
        strcpy(k + n, K_WAIT K_UP "x" K_WAIT "r" K_WAIT K_WAIT "p" K_WAIT K_UP K_WAIT "p" K_WAIT K_WAIT "q");
        tw_deaths = tw_restarts = 0;
        sc_waits = 0;
        CHECK(run_snake(k, 777) == 0);
        CHECK(tw_deaths == 1 && tw_restarts == 1 && sc_waits == 19 + 8);
        CHECK(sc_bad_cells == 0 && sc_bad_frame == 0 && sc_bad_time == 0 && sc_bad_text == 0);
        CHECK(says("OYUN BITTI") && says("duraklatildi") && says("\x1b[35;45mXX"));
        /* Duraklamada verilen "yukari" yok sayildi: yilan hala saga gidiyor. (Ikiz, son zaman
         * asimina kadar olan 3 adimi atti; sonuncusunun adimi cikistan once ekranla karsilastirilmaz.) */
        CHECK(!tw_paused && !tw_over && snake_head(&twin) == CELL(22, 13) && twin.dir == SNAKE_RIGHT);
    }

    for (uint32_t i = 0; i < sizeof quit_keys / sizeof quit_keys[0]; i++) {
        static char k[16];

        /* tusun ARKASINDAKI zaman asimlari tuketilmemeli: oyun gercekten o tusta bitti */
        strcpy(k, quit_keys[i]);
        strcat(k, K_WAIT K_WAIT);
        sc_waits = 0;
        CHECK(run_snake(k, 1) == 0 && sc_bad_time == 0 && cur_x == 0 && cur_y == 0);
        CHECK(sc_waits == (quit_keys[i][0] == 0 ? 2u : 0u));
        CHECK(*keys == (quit_keys[i][0] == 0 ? 0 : K_WAIT[0]));
    }
    /* buyuk harfler: P duraklatir / surdurur, R yeniden baslatir */
    {
        static char k[128];

        tw_deaths = tw_restarts = 0;
        sc_waits = 0;
        strcpy(k, K_WAIT "P" K_WAIT K_WAIT "P" K_WAIT);
        memset(k + strlen(k), K_WAIT[0], 21);
        strcat(k, "R" K_WAIT K_WAIT K_WAIT "q");
        CHECK(run_snake(k, 4242) == 0 && tw_deaths == 1 && tw_restarts == 1 && sc_waits == 4 + 21 + 3);
        CHECK(sc_bad_cells == 0 && sc_bad_frame == 0 && sc_bad_time == 0 && sc_bad_text == 0);
        CHECK(!tw_over && !tw_paused && snake_head(&twin) == CELL(21, 13));
    }
    /* olunce de her cikis tusu calisir */
    for (uint32_t i = 0; i < sizeof quit_keys / sizeof quit_keys[0]; i++) {
        static char k[64];

        memset(k, K_WAIT[0], 21);
        strcpy(k + 21, quit_keys[i]);
        CHECK(run_snake(k, 1) == 0 && says("OYUN BITTI") && says("\x1b[?25h"));
    }
}

/* Betigi ureten ikinci ikiz: yeme dogru oynar, ara sira rastgele tusa basar. */
static void test_main_random(void)
{
    static char script[20000];
    static snake_t gen;
    static const char pool[] = K_UP K_DOWN K_LEFT K_RIGHT "wasdWASDxz ";
    uint32_t total_eats = 0, total_deaths = 0, total_restarts = 0, total_waits = 0;

    printf("snake: ana dongu, rastgele oyunlar\n");
    sc_bad_cells = sc_bad_frame = sc_bad_time = sc_bad_text = 0;
    lcg_state = 99;
    for (uint32_t g = 0; g < 30; g++) {
        uint32_t start = 1000 + g * 7919;
        uint32_t ms = start;
        uint32_t n = 0;
        int over = 0, paused = 0;

        snake_init(&gen, start);
        while (n < sizeof script - 8) {
            uint32_t r = lcg() % 100;
            char ch;

            if (over) {
                ch = r < 30 ? K_WAIT[0] : r < 80 ? 'r' : 'x';
            } else if (paused) {
                ch = r < 30 ? K_WAIT[0] : r < 70 ? 'p' : K_UP[0];
            } else if (r < 45) {
                ch = K_WAIT[0];
            } else if (r < 88) {
                int hx = snake_head(&gen) % SNAKE_W, hy = snake_head(&gen) / SNAKE_W;
                int fx = gen.food % SNAKE_W, fy = gen.food / SNAKE_W;

                ch = fx != hx && (fy == hy || (lcg() & 1u)) ? (fx > hx ? K_RIGHT[0] : K_LEFT[0])
                                                              : (fy > hy ? K_DOWN[0] : K_UP[0]);
            } else if (r < 90) {
                ch = 'p';
            } else {
                ch = pool[lcg() % (sizeof pool - 1)];
            }
            script[n++] = ch;
            /* ureticinin kendi durumu (ikizle ayni kurallar; saat de yurutulur) */
            if (ch == K_WAIT[0]) {
                ms += over || paused ? 1000u : snake_period(gen.score);
                if (!over && !paused && snake_step(&gen) == SNAKE_DEAD) {
                    over = 1;
                }
            } else if (over) {
                if (ch == 'r') {
                    snake_init(&gen, ms ^ gen.rng);
                    over = 0;
                }
            } else if (ch == 'p') {
                paused = !paused;
            } else if (!paused) {
                uint8_t c = (uint8_t)ch;

                (void)snake_turn(&gen, c == 0x80 || c == 'w' || c == 'W' ? SNAKE_UP :
                                       c == 0x83 || c == 'd' || c == 'D' ? SNAKE_RIGHT :
                                       c == 0x81 || c == 's' || c == 'S' ? SNAKE_DOWN :
                                       c == 0x82 || c == 'a' || c == 'A' ? SNAKE_LEFT : 99);
            }
        }
        strcpy(script + n, K_WAIT K_WAIT "q");
        tw_eats = tw_deaths = tw_restarts = 0;
        sc_waits = 0;
        CHECK(run_snake(script, start) == 0 && n_bad == 0);
        total_eats += tw_eats;
        total_deaths += tw_deaths;
        total_restarts += tw_restarts;
        total_waits += sc_waits;
    }
    CHECK(sc_bad_cells == 0);
    CHECK(sc_bad_frame == 0);
    CHECK(sc_bad_time == 0);
    CHECK(sc_bad_text == 0);
    CHECK(total_eats > 500 && total_deaths > 100 && total_restarts > 100 && total_waits > 100000);
    printf("  %u ekran karsilastirmasi, %u yem, %u olum, %u yeniden baslatma\n",
           (unsigned)total_waits, (unsigned)total_eats, (unsigned)total_deaths, (unsigned)total_restarts);
}

static void test_shell_snake(void)
{
    printf("shell: snake\n");
    boot();
    CHECK(ex("rm /etc/rc") == 0);
    on_wait = 0;
    session("snake\n" K_WAIT K_UP K_WAIT "q" "echo bitti\n");
    CHECK(strcmp(scr[0], "termos:/home$ echo bitti") != 0);     /* satir bosluklarla dolu: asagida karsilastirilir */
    CHECK(row_has(0, "termos:/home$ echo bitti") && row_has(1, "bitti") && !row_has(1, "#"));
    CHECK(strcmp(cur_row(), "termos:/home$") == 0);
    CHECK(ex("snake > /home/s.txt") == -E_INVAL && says("yalnizca klavyeden"));
    CHECK(ex("snake x") == -E_INVAL && says("kullanim: snake"));
    CHECK(ex("help snake") == 0 && says("yilan"));
    put_file("/home/b.sh", "snake" NL);
    CHECK(exists("/home/b.sh") && file_is("/home/b.sh", "snake" NL));
    CHECK(ex("sh /home/b.sh") == 0 && says("yalnizca klavyeden"));
}

/* ---------------------------------------------------------------- ekran koruyucu */

static void test_saver(void)
{
    static const uint8_t mode1[] = { GPU_OP_GFX_MODE, GFX_MODE_GFX };
    static const uint8_t mode0[] = { GPU_OP_GFX_MODE, GFX_MODE_TEXT };
    uint8_t  want[512];
    uint32_t wn = 0;
    uint32_t t0;

    printf("ekran koruyucu\n");

    /* cube_saver: yalnizca grafik modu, tty'ye tek bayt yazmaz, ilk tusta cikar ve tusu yutar */
    boot();
    cap_reset();
    on_wait = 0;
    keys = K_WAIT K_WAIT K_UP "z";
    CHECK(cube_saver() == 0);
    memcpy(want, mode1, 2); wn = 2;
    wn += cube_build(0.5f, 0.6f, 0, want + wn);
    CHECK(gfx_len > wn + 2 && memcmp(gfx_log, want, wn) == 0);
    CHECK(memcmp(gfx_log + gfx_len - 2, mode0, 2) == 0 && gfxdev_owner() == -1);
    CHECK(gfx_frames == 1 + 3 + 1 && cap_len == 0);
    CHECK(*keys == 'z');                                /* ok tusu cikardi (hiz degistirmedi) ve yutuldu */
    {
        uint32_t tris = 0;                              /* dolu kup: LINE yok */

        for (uint32_t i = 2; i + 2 < gfx_len; ) {
            int l = gfx_packet_len(gfx_log + i, gfx_len - i);

            CHECK(l > 0 && gfx_log[i] != GPU_OP_LINE);
            tris += gfx_log[i] == GPU_OP_TRI;
            i += (uint32_t)l;
        }
        CHECK(tris >= 6);
    }
    CHECK(CUBE_SAVER_MS == 60000);
    {
        static char many[160];                          /* 1 saniyeden uzun: FPS yazisi da cikmaz */

        boot();
        cap_reset();
        memset(many, K_WAIT[0], 150);
        many[150] = 'q';
        keys = many;
        host_ms = 0;
        CHECK(cube_saver() == 0 && host_ms > 2000 && cap_len == 0 && gfx_frames == 1 + 151 + 1);
    }

    /* shell: istemde sure dolunca baslar; ekran ve yarim yazilmis satir oldugu gibi kalir */
    boot();
    CHECK(ex("rm /etc/rc") == 0);
    gfx_reset();
    host_ms = 0;
    session("echo bir\n" "ech" K_WAIT K_WAIT K_WAIT "x" "o iki\n");
    CHECK(row_has(0, "TermOS shell"));                  /* oturum basligi: ekran silinmedi */
    CHECK(row_has(1, "termos:/home$ echo bir") && row_has(2, "bir"));
    CHECK(row_has(3, "termos:/home$ echo iki") && row_has(4, "iki") && !row_has(3, "x"));
    CHECK(strcmp(cur_row(), "termos:/home$") == 0 && !says("\x1b[2J"));
    CHECK(gfx_frames == 1 + 3 + 1 && memcmp(gfx_log, mode1, 2) == 0);
    CHECK(memcmp(gfx_log + gfx_len - 2, mode0, 2) == 0 && gfxdev_owner() == -1);
    CHECK(host_ms >= CUBE_SAVER_MS && host_ms < CUBE_SAVER_MS + 1000);

    /* sure dolmadan tus gelirse baslamaz */
    gfx_reset();
    session("echo uc\n");
    CHECK(gfx_frames == 0 && row_has(2, "uc"));

    /* iki kez ust uste: her sure dolumunda yeniden baslar */
    gfx_reset();
    t0 = host_ms;
    session(K_WAIT "a" K_WAIT "b" "echo dort\n");
    CHECK(gfx_frames == 2 * (1 + 1 + 1) && row_has(1, "termos:/home$ echo dort") && row_has(2, "dort"));
    CHECK(host_ms - t0 >= 2 * CUBE_SAVER_MS);

    /* FPGA cevap vermiyor: iz birakmadan gecilir, shell calismayi surdurur */
    gfx_reset();
    gfx_stuck = 1;
    session(K_WAIT "echo bes\n");
    CHECK(row_has(1, "termos:/home$ echo bes") && row_has(2, "bes") && !says("gfx") && gfxdev_owner() == -1);
    gfx_stuck = 0;

    /* komut calisirken (top) sure dolumu koruyucuyu baslatmaz */
    gfx_reset();
    session("top\n" K_WAIT K_WAIT "q");
    CHECK(gfx_frames == 0);
}

int main(void)
{
    setvbuf(stdout, 0, _IONBF, 0);
    test_init();
    test_turn();
    test_step();
    test_full();
    test_random();
    test_main_basic();
    test_main_random();
    test_shell_snake();
    test_saver();
    printf("%d kontrol, %d hata\n%s: test_snake\n", checks, failures, failures == 0 ? "PASS" : "FAIL");
    return failures == 0 ? 0 : 1;
}
