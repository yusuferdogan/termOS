/*
 * cube.c — donen 3B kup
 *
 * Is bolumu (gercek ekran kartlarindaki gibi):
 *   STM32 (burasi) : kose noktasi isleme: 8 koseyi dondur, perspektifle ekrana
 *                    izdusur, arkaya bakan yuzleri ele
 *   FPGA           : rasterlestirme: ucgenlerin / cizgilerin piksellerini boya
 *
 * Yalnizca sistem cagrilarini kullanir: grafik komutlari /dev/gfx'e paket
 * olarak yazilir, tuslar ve baslik satiri tty uzerinden gider.
 *
 * Kup: koseler (+-1, +-1, +-1). Kose numarasinin bit 0'i x, bit 1'i y, bit 2'si
 * z isaretidir (1 = +1). Kamera z ekseninde, kupun merkezinden CUBE_DIST geride
 * durur ve +z yonune bakar:
 *
 *   derinlik = z + CUBE_DIST
 *   ekran_x  = 80 + CUBE_FOCAL * x / derinlik
 *   ekran_y  = 60 - CUBE_FOCAL * y / derinlik      (ekranda y asagi dogru artar)
 *
 * CUBE_FOCAL ve CUBE_DIST, kup hangi acida olursa olsun ekrandan tasmayacak
 * sekilde secildi (kosenin merkezden uzakligi kok(3); en buyuk izdusum
 * 150 * tan(asin(kok(3) / 5)) ~ 55 piksel < 60).
 *
 * Arka yuz eleme: her yuzun koseleri, disaridan bakinca hep ayni donus yonunde
 * siralidir. Izdusumu alinmis ilk uc kosenin 2B capraz carpimi pozitifse yuz
 * kameraya bakiyordur; degilse arkadadir ve cizilmez. Kup disbukey oldugu icin
 * gorunen yuzler birbirini ortmez: derinlik tamponu gerekmez.
 *
 * Kare hizi: her karenin sonunda SWAP gonderilir, sonra /dev/gfx'ten 1 bayt
 * okunur; okuma, tampon degisimi (bir sonraki vsync) gerceklesene kadar
 * bekler. Boylece dongu ekranin 60 Hz'ine baglanir.
 */
#include "cube.h"
#include "fmt.h"
#include "syscall.h"

#define ESC             "\x1b"
#define KEY_CTRL_C      0x03
#define KEY_CTRL_Q      0x11
#define PI              3.14159265f
#define HALF_PI         1.57079633f
#define TWO_PI          6.28318531f

#define CENTER_X        80.0f
#define CENTER_Y        60.0f
#define FPS_PERIOD_MS   1000u
#define FPS_COL         "72"            /* "FPS: nn" bu sutunda baslar (1'den sayilir) */

/* Yuzler: koseler disaridan bakinca ayni yonde; renkler COL_* (bit 2 R, 1 G, 0 B). */
static const uint8_t faces[6][5] = {
    { 0, 2, 3, 1, COL_RED     },        /* z = -1 (baslangicta kameraya bakan yuz) */
    { 4, 5, 7, 6, COL_GREEN   },        /* z = +1 */
    { 0, 4, 6, 2, COL_BLUE    },        /* x = -1 */
    { 1, 3, 7, 5, COL_YELLOW  },        /* x = +1 */
    { 0, 1, 5, 4, COL_CYAN    },        /* y = -1 */
    { 2, 6, 7, 3, COL_MAGENTA },        /* y = +1 */
};

static const uint8_t edges[12][2] = {
    { 0, 1 }, { 2, 3 }, { 4, 5 }, { 6, 7 },     /* x yonunde */
    { 0, 2 }, { 1, 3 }, { 4, 6 }, { 5, 7 },     /* y yonunde */
    { 0, 4 }, { 1, 5 }, { 2, 6 }, { 3, 7 },     /* z yonunde */
};

/* ------------------------------------------------------------- matematik */

/* -pi..pi icin: once -pi/2..pi/2'ye katlanir (sin(pi - x) = sin(x)), sonra
 * Taylor serisi x - x^3/3! + x^5/5! - x^7/7! + x^9/9! (hata < 0,00001). */
float cube_sin(float x)
{
    float x2;

    if (x > HALF_PI) {
        x = PI - x;
    } else if (x < -HALF_PI) {
        x = -PI - x;
    }
    x2 = x * x;
    return x * (1.0f + x2 * (-1.0f / 6.0f + x2 * (1.0f / 120.0f +
               x2 * (-1.0f / 5040.0f + x2 * (1.0f / 362880.0f)))));
}

float cube_cos(float x)
{
    x += HALF_PI;                       /* cos(x) = sin(x + pi/2) */
    if (x > PI) {
        x -= TWO_PI;
    }
    return cube_sin(x);
}

static int16_t clamp_px(float v, int max)
{
    int i = (int)v;                     /* v >= 0 icin asagi yuvarlar; cagiran 0,5 ekler */

    if (v < 0.0f) {
        return 0;
    }
    return (int16_t)(i > max ? max : i);
}

void cube_project(float ax, float ay, cube_pt_t out[8])
{
    float sx = cube_sin(ax);
    float cx = cube_cos(ax);
    float sy = cube_sin(ay);
    float cy = cube_cos(ay);

    for (uint32_t i = 0; i < 8; i++) {
        float x = (i & 1u) != 0 ? 1.0f : -1.0f;
        float y = (i & 2u) != 0 ? 1.0f : -1.0f;
        float z = (i & 4u) != 0 ? 1.0f : -1.0f;
        float y1 = y * cx - z * sx;             /* X ekseni etrafinda */
        float z1 = y * sx + z * cx;
        float x2 = x * cy + z1 * sy;            /* Y ekseni etrafinda */
        float z2 = -x * sy + z1 * cy;
        float scale = CUBE_FOCAL / (z2 + CUBE_DIST);

        out[i].x = clamp_px(CENTER_X + 0.5f + x2 * scale, GFX_W - 1);
        out[i].y = clamp_px(CENTER_Y + 0.5f - y1 * scale, GFX_H - 1);
    }
}

static uint32_t put_tri(uint8_t *p, const cube_pt_t *a, const cube_pt_t *b, const cube_pt_t *c,
                        uint8_t color)
{
    p[0] = GPU_OP_TRI;
    p[1] = (uint8_t)a->x;  p[2] = (uint8_t)a->y;
    p[3] = (uint8_t)b->x;  p[4] = (uint8_t)b->y;
    p[5] = (uint8_t)c->x;  p[6] = (uint8_t)c->y;
    p[7] = color;
    return 8;
}

uint32_t cube_build(float ax, float ay, int wire, uint8_t *pkt)
{
    cube_pt_t pt[8];
    uint32_t  n = 0;

    cube_project(ax, ay, pt);
    pkt[n++] = GPU_OP_GFX_CLEAR;
    pkt[n++] = COL_BLACK;
    if (wire) {
        for (uint32_t i = 0; i < 12; i++) {
            const cube_pt_t *a = &pt[edges[i][0]];
            const cube_pt_t *b = &pt[edges[i][1]];

            pkt[n++] = GPU_OP_LINE;
            pkt[n++] = (uint8_t)a->x;  pkt[n++] = (uint8_t)a->y;
            pkt[n++] = (uint8_t)b->x;  pkt[n++] = (uint8_t)b->y;
            pkt[n++] = COL_WHITE;
        }
    } else {
        for (uint32_t i = 0; i < 6; i++) {
            const cube_pt_t *a = &pt[faces[i][0]];
            const cube_pt_t *b = &pt[faces[i][1]];
            const cube_pt_t *c = &pt[faces[i][2]];
            const cube_pt_t *d = &pt[faces[i][3]];
            int32_t cross = (int32_t)(b->x - a->x) * (c->y - a->y) -
                            (int32_t)(b->y - a->y) * (c->x - a->x);

            if (cross <= 0) {
                continue;               /* arkaya bakiyor (ya da tam yandan): cizme */
            }
            n += put_tri(pkt + n, a, b, c, faces[i][4]);
            n += put_tri(pkt + n, a, c, d, faces[i][4]);
        }
    }
    pkt[n++] = GPU_OP_SWAP;
    return n;
}

/* ---------------------------------------------------------------- ana dongu */

static float wrap(float a)
{
    if (a > PI) {
        a -= TWO_PI;
    } else if (a < -PI) {
        a += TWO_PI;
    }
    return a;
}

static float bump(float speed, float delta)
{
    speed += delta;
    if (speed > CUBE_SPEED_MAX) {
        speed = CUBE_SPEED_MAX;
    } else if (speed < -CUBE_SPEED_MAX) {
        speed = -CUBE_SPEED_MAX;
    }
    return speed;
}

static void show_fps(uint32_t fps)
{
    char     line[32];
    char     num[12];
    uint32_t n = 0;
    const char *head = ESC "[1;" FPS_COL "HFPS: ";

    while (*head != '\0') {
        line[n++] = *head++;
    }
    (void)fmt_u32(fps, num);
    for (uint32_t i = 0; num[i] != '\0'; i++) {
        line[n++] = num[i];
    }
    line[n++] = ' ';                    /* onceki daha uzun sayinin kalintisini sil */
    line[n++] = ' ';
    (void)sys_write(1, line, n);
}

/* saver != 0: ekran koruyucu. Yalnizca grafik katmani gosterilir (GFX_MODE 1) ve
 * tty'ye hicbir sey yazilmaz: metin bellegi oldugu gibi kalir, cikista ekran
 * eski haliyle geri gelir. Herhangi bir tus cikarir (tus tuketilir). */
static int cube_run(int wire, int saver)
{
    static const char enter_seq[] = ESC "[0m" ESC "[2J" ESC "[?25l" ESC "[33m" ESC "[1;2H"
                                    "cube" ESC "[0m" "  q: cikis  oklar: donme hizi  w: tel kafes";
    static const char leave_seq[] = ESC "[0m" ESC "[2J" ESC "[H" ESC "[?25h";
    static const uint8_t mode_overlay[2] = { GPU_OP_GFX_MODE, GFX_MODE_OVERLAY };
    static const uint8_t mode_gfx[2] = { GPU_OP_GFX_MODE, GFX_MODE_GFX };
    static uint8_t pkt[CUBE_PKT_MAX];
    float    ax = 0.5f;
    float    ay = 0.6f;
    float    wx = CUBE_SPEED_X0;
    float    wy = CUBE_SPEED_Y0;
    uint32_t frames = 0;
    uint32_t t0;
    uint8_t  key;
    uint8_t  st;
    int      result = 0;
    int      quit = 0;
    int      fd = sys_open("/dev/gfx", O_RDWR);

    if (fd < 0) {
        return fd;
    }
    if (!saver) {
        (void)sys_write(1, enter_seq, sizeof enter_seq - 1);
    }
    result = saver ? sys_write(fd, mode_gfx, sizeof mode_gfx)
                   : sys_write(fd, mode_overlay, sizeof mode_overlay);
    t0 = sys_uptime_ms();
    while (result >= 0 && !quit) {
        uint32_t n = cube_build(ax, ay, wire, pkt);
        uint32_t now;

        result = sys_write(fd, pkt, n);
        if (result < 0) {
            break;
        }
        result = sys_read(fd, &st, 1);          /* tampon degisimine kadar bekler */
        if (result < 0) {
            break;
        }
        ax = wrap(ax + wx);
        ay = wrap(ay + wy);
        frames++;
        now = sys_uptime_ms();
        if (!saver && now - t0 >= FPS_PERIOD_MS) {
            show_fps(frames * 1000u / (now - t0));
            frames = 0;
            t0 = now;
        }
        while (!quit && sys_poll(0, 0) > 0) {
            if (sys_read(0, &key, 1) != 1) {
                quit = 1;               /* dosya sonu (yalnizca testlerde) */
                break;
            }
            if (saver) {
                quit = 1;
                break;
            }
            switch (key) {
            case KEY_UP:    wx = bump(wx, CUBE_STEP);  break;
            case KEY_DOWN:  wx = bump(wx, -CUBE_STEP); break;
            case KEY_RIGHT: wy = bump(wy, CUBE_STEP);  break;
            case KEY_LEFT:  wy = bump(wy, -CUBE_STEP); break;
            case 'w':
            case 'W':
                wire = !wire;
                break;
            case 'q':
            case 'Q':
            case KEY_ESC:
            case KEY_CTRL_C:
            case KEY_CTRL_Q:
                quit = 1;
                break;
            default:
                break;
            }
        }
    }
    (void)sys_close(fd);                /* aygit kapaninca metin moduna doner */
    if (!saver) {
        (void)sys_write(1, leave_seq, sizeof leave_seq - 1);
    }
    return result < 0 ? result : 0;
}

int cube_main(int wire)
{
    return cube_run(wire, 0);
}

int cube_saver(void)
{
    return cube_run(0, 1);
}
