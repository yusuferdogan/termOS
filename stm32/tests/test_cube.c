/*
 * test_cube.c — cube uygulamasi ve /dev/gfx aygitinin PC testleri
 *
 * cube gercek VFS + gercek devfs + gercek gfxdev.c ile calistirilir; yalnizca
 * en alttaki surucu (gfx_send / gfx_status) sahtedir (host_env.h): gonderilen
 * baytlar gfx_log'da toplanir. FPGA'nin kendisi (rasterizer) burada SINANMAZ;
 * onu fpga/sim/gfx_raster_tb.v ve gfx_top_tb.v sinar.
 *
 * Denetlenenler:
 *   - cube_sin / cube_cos: libm ile karsilastirma
 *   - izdusum: bilinen acilarda elle hesaplanan koseler; her acida ekranin icinde
 *   - arka yuz eleme: gorunen yuzler, libm ile bagimsiz hesaplanan "yuz normali
 *     kameraya bakiyor mu" sonucuyla ayni
 *   - paket bicimi (dolu ve tel kafes)
 *   - /dev/gfx: gecersiz paket, parcalama, dolu FIFO'da bekleme, zaman asimi,
 *     tek acilis, kapaninca metin modu
 *   - cube_main: kare dongusu, tuslar, FPS, hata durumunda ekranin geri gelmesi
 *   - shell: cube komutu
 *
 * Calistirma: stm32 klasorunde "make test".
 */
#include <math.h>
#include "host_env.h"
#include "cube.h"

#define PI_D 3.14159265358979323846

/* ------------------------------------------------------------ yardimcilar */

/* Ekranin y. satiri (sondaki bosluklar atilmis) */
static const char *row(int y)
{
    static char line[CON_COLS + 1];
    int n = CON_COLS;

    memcpy(line, scr[y], CON_COLS);
    while (n > 0 && line[n - 1] == ' ') {
        n--;
    }
    line[n] = '\0';
    return line;
}

/* Paketi komut komut yurur; her komut gecerli mi. Donus: komut sayisi, -1 bozuk. */
static int walk(const uint8_t *p, uint32_t n)
{
    uint32_t pos = 0;
    int count = 0;

    while (pos < n) {
        int l = gfx_packet_len(p + pos, n - pos);

        if (l < 0) {
            return -1;
        }
        pos += (uint32_t)l;
        count++;
    }
    return count;
}

/* Paketteki TRI'lerin renk kumesi (bit maskesi) ve sayisi. */
static uint32_t tri_colors(const uint8_t *p, uint32_t n, int *tris)
{
    uint32_t pos = 0;
    uint32_t mask = 0;

    *tris = 0;
    while (pos < n) {
        int l = gfx_packet_len(p + pos, n - pos);

        if (l < 0) {
            break;
        }
        if (p[pos] == GPU_OP_TRI) {
            mask |= 1u << p[pos + 7];
            (*tris)++;
        }
        pos += (uint32_t)l;
    }
    return mask;
}

/* Bagimsiz referans: yuzun normali (dondurulmus) kameraya bakiyor mu.
 * Kamera (0, 0, -D)'de; yuz merkezi = normal. Gorunur <=> normal . (merkez - kamera) < 0
 * <=> 1 + nz * D < 0. Donus: nz + 1/D (negatifse gorunur). */
static double facing(int axis, int sign, double ax, double ay)
{
    double x = axis == 0 ? sign : 0;
    double y = axis == 1 ? sign : 0;
    double z = axis == 2 ? sign : 0;
    double z1 = y * sin(ax) + z * cos(ax);
    double z2 = -x * sin(ay) + z1 * cos(ay);

    return z2 + 1.0 / (double)CUBE_DIST;
}

/* cube.c'deki yuz sirasi ve renkleri (bagimsiz kopya: degisirse test yakalar) */
static const struct {
    int axis, sign, color;
} face_ref[6] = {
    { 2, -1, COL_RED }, { 2, 1, COL_GREEN }, { 0, -1, COL_BLUE },
    { 0, 1, COL_YELLOW }, { 1, -1, COL_CYAN }, { 1, 1, COL_MAGENTA },
};

/* ------------------------------------------------------------------ testler */

static void test_math(void)
{
    double worst = 0;

    printf("cube: sinus / kosinus\n");
    for (int i = -1000; i <= 1000; i++) {
        double x = PI_D * i / 1000.0;
        double es = fabs((double)cube_sin((float)x) - sin(x));
        double ec = fabs((double)cube_cos((float)x) - cos(x));

        if (es > worst) worst = es;
        if (ec > worst) worst = ec;
    }
    CHECK(worst < 2e-5);
    CHECK(cube_sin(0.0f) == 0.0f);
    CHECK(fabs((double)cube_sin(1.5707963f) - 1.0) < 1e-5 && fabs((double)cube_cos(0.0f) - 1.0) < 1e-5);
    CHECK(fabs((double)cube_sin(-1.5707963f) + 1.0) < 1e-5 && fabs((double)cube_cos(3.1415926f) + 1.0) < 1e-5);
}

static void test_project(void)
{
    cube_pt_t pt[8];
    int bad = 0;

    printf("cube: izdusum\n");
    /* Bagimsiz referans (double + libm): her kose ideal konumun yarim pikselinden
     * (+ float hatasi) uzakta olamaz. */
    for (int i = -8; i <= 8; i++) {
        for (int j = -8; j <= 8; j++) {
            double ax = PI_D * i / 8.0, ay = PI_D * j / 8.0;

            cube_project((float)ax, (float)ay, pt);
            for (int k = 0; k < 8; k++) {
                double x = (k & 1) ? 1 : -1, y = (k & 2) ? 1 : -1, z = (k & 4) ? 1 : -1;
                double y1 = y * cos(ax) - z * sin(ax);
                double z1 = y * sin(ax) + z * cos(ax);
                double x2 = x * cos(ay) + z1 * sin(ay);
                double z2 = -x * sin(ay) + z1 * cos(ay);
                double ix = 80.0 + 150.0 * x2 / (z2 + 5.0);
                double iy = 60.0 - 150.0 * y1 / (z2 + 5.0);

                if (fabs(pt[k].x - ix) > 0.51 || fabs(pt[k].y - iy) > 0.51) {
                    bad++;
                }
            }
        }
    }
    CHECK(bad == 0);
    /* Aci 0, elle: on yuz (z = -1) derinlik 4 -> 150 / 4 = 37,5 piksel; arka yuz derinlik 6 -> 25.
     * 37,5 tam yarim piksel oldugu icin on yuzde iki komsu degerden biri kabul edilir. */
    cube_project(0.0f, 0.0f, pt);
    CHECK((pt[0].x == 42 || pt[0].x == 43) && (pt[0].y == 97 || pt[0].y == 98));    /* (-1, -1, -1) */
    CHECK((pt[3].x == 117 || pt[3].x == 118) && (pt[3].y == 22 || pt[3].y == 23)); /* (+1, +1, -1) */
    CHECK(pt[4].x == 55 && pt[4].y == 85);      /* (-1, -1, +1): 80 - 25; 60 + 25 */
    CHECK(pt[7].x == 105 && pt[7].y == 35);     /* (+1, +1, +1) */
    CHECK(pt[0].x < pt[4].x && pt[0].y > pt[4].y);      /* yakin yuz daha buyuk gorunur (perspektif) */
    /* Her acida ekranin icinde (baslik satirinin altinda, kenarlara degmeden) */
    for (int i = -40; i <= 40; i++) {
        for (int j = -40; j <= 40; j++) {
            cube_project((float)(PI_D * i / 40.0), (float)(PI_D * j / 40.0), pt);
            for (int k = 0; k < 8; k++) {
                if (pt[k].x < 24 || pt[k].x > 136 || pt[k].y < 4 || pt[k].y > 116) {
                    bad++;
                }
            }
        }
    }
    CHECK(bad == 0);
}

static void test_build(void)
{
    cube_pt_t p0[8];
    uint8_t  pkt[CUBE_PKT_MAX + 8];
    uint32_t n;
    int tris;
    int mismatch = 0, bad_fmt = 0, bad_count = 0, tested = 0, too_long = 0;

    printf("cube: paket ve arka yuz eleme\n");
    memset(pkt, 0xEE, sizeof pkt);
    /* Aci 0: yalnizca on yuz (kirmizi), koseler 0-2-3 ve 0-3-1 */
    n = cube_build(0.0f, 0.0f, 0, pkt);
    cube_project(0.0f, 0.0f, p0);
    {
        const uint8_t front[] = {
            GPU_OP_GFX_CLEAR, COL_BLACK,
            GPU_OP_TRI, (uint8_t)p0[0].x, (uint8_t)p0[0].y, (uint8_t)p0[2].x, (uint8_t)p0[2].y,
                        (uint8_t)p0[3].x, (uint8_t)p0[3].y, COL_RED,
            GPU_OP_TRI, (uint8_t)p0[0].x, (uint8_t)p0[0].y, (uint8_t)p0[3].x, (uint8_t)p0[3].y,
                        (uint8_t)p0[1].x, (uint8_t)p0[1].y, COL_RED,
            GPU_OP_SWAP,
        };

        CHECK(n == sizeof front && memcmp(pkt, front, sizeof front) == 0);
    }
    CHECK(pkt[n] == 0xEE);

    for (int i = -60; i < 60; i++) {
        for (int j = -60; j < 60; j++) {
            double ax = PI_D * (i + 0.37) / 60.0;
            double ay = PI_D * (j + 0.21) / 60.0;
            uint32_t want = 0, got;
            int sure = 1;

            n = cube_build((float)ax, (float)ay, 0, pkt);
            if (n > CUBE_PKT_MAX) too_long++;
            if (walk(pkt, n) < 0 || pkt[0] != GPU_OP_GFX_CLEAR || pkt[n - 1] != GPU_OP_SWAP) bad_fmt++;
            got = tri_colors(pkt, n, &tris);
            if (tris < 2 || tris > 6 || (tris % 2) != 0) bad_count++;
            for (int f = 0; f < 6; f++) {
                double d = facing(face_ref[f].axis, face_ref[f].sign, ax, ay);

                if (fabs(d) < 0.03) {
                    sure = 0;           /* yuz neredeyse tam yandan: yuvarlama ikisini de verebilir */
                }
                if (d < 0) {
                    want |= 1u << face_ref[f].color;
                }
            }
            if (sure) {
                tested++;
                if (got != want) mismatch++;
            }
        }
    }
    CHECK(too_long == 0 && bad_fmt == 0 && bad_count == 0);
    CHECK(tested > 10000 && mismatch == 0);

    /* Tel kafes: 12 cizgi, hepsi beyaz, uclari izdusum noktalari */
    {
        cube_pt_t pt[8];
        int lines = 0, ok = 1;

        n = cube_build(0.4f, -1.1f, 1, pkt);
        cube_project(0.4f, -1.1f, pt);
        CHECK(n == 2 + 12 * 6 + 1 && walk(pkt, n) == 14);
        for (uint32_t pos = 2; pos + 6 <= n - 1; pos += 6) {
            int a = -1, b = -1;

            if (pkt[pos] != GPU_OP_LINE || pkt[pos + 5] != COL_WHITE) ok = 0;
            for (int k = 0; k < 8; k++) {
                if (pt[k].x == pkt[pos + 1] && pt[k].y == pkt[pos + 2]) a = k;
                if (pt[k].x == pkt[pos + 3] && pt[k].y == pkt[pos + 4]) b = k;
            }
            /* bir kenar, tek koordinati farkli iki koseyi birlestirir */
            if (a < 0 || b < 0 || ((a ^ b) != 1 && (a ^ b) != 2 && (a ^ b) != 4)) ok = 0;
            lines++;
        }
        CHECK(ok && lines == 12);
    }
}

static void test_gfxdev(void)
{
    static const uint8_t ok1[] = { GPU_OP_GFX_CLEAR, 3, GPU_OP_LINE, 1, 2, 3, 4, 5,
                                   GPU_OP_TRI, 1, 2, 3, 4, 5, 6, 7, GPU_OP_SWAP };
    static const uint8_t bad_op[] = { GPU_OP_GFX_CLEAR, 3, 0x15, 0 };
    static const uint8_t text_op[] = { GPU_OP_CLEAR, 7 };
    static const uint8_t half_tri[] = { GPU_OP_SWAP, GPU_OP_TRI, 1, 2, 3, 4, 5, 6 };
    static const uint8_t bad_mode[] = { GPU_OP_GFX_MODE, 3 };
    static const uint8_t mode1[] = { GPU_OP_GFX_MODE, GFX_MODE_GFX };
    uint8_t big[40 * 8];
    uint8_t st = 0xEE;
    int fd, fd2;

    printf("/dev/gfx\n");
    boot();
    CHECK(gfxdev_owner() == -1);
    fd = sys_open("/dev/gfx", O_RDWR);
    CHECK(fd >= 0 && gfxdev_owner() == T);
    CHECK(sys_open("/dev/gfx", O_RDWR) == -E_BUSY);         /* tek acilis */
    CHECK(sys_open("/dev/gfx", O_RDONLY) == -E_BUSY);
    fd2 = sys_open("/dev/null", O_RDWR);                    /* reddedilen acilis fd tuketmedi */
    CHECK(fd2 == fd + 1 && sys_close(fd2) == 0);

    /* gecerli paket: aynen, tek cercevede */
    CHECK(sys_write(fd, ok1, sizeof ok1) == (int)sizeof ok1);
    CHECK(gfx_frames == 1 && gfx_len == sizeof ok1 && memcmp(gfx_log, ok1, sizeof ok1) == 0);
    CHECK(sys_write(fd, mode1, 2) == 2 && gfx_frames == 2);
    CHECK(sys_write(fd, ok1, 0) == 0 && gfx_frames == 2);

    /* gecersiz paketler: hicbir sey gonderilmez */
    CHECK(sys_write(fd, bad_op, sizeof bad_op) == -E_INVAL);
    CHECK(sys_write(fd, text_op, sizeof text_op) == -E_INVAL);     /* metin komutu buradan gecmez */
    CHECK(sys_write(fd, half_tri, sizeof half_tri) == -E_INVAL);
    CHECK(sys_write(fd, bad_mode, sizeof bad_mode) == -E_INVAL);
    CHECK(sys_write(fd, ok1, sizeof ok1 - 2) == -E_INVAL);          /* TRI'nin son bayti eksik */
    CHECK(gfx_frames == 2 && gfx_len == sizeof ok1 + 2);

    /* okuma: SWAP gerceklesene kadar bekler (sahte surucu: 16 sorgu) */
    host_ms = 0;                /* 16 sorgunun biri yukaridaki ikinci yazmada harcandi */
    CHECK(sys_read(fd, &st, 1) == 1 && st == 0 && host_ms == 15);
    CHECK(sys_read(fd, &st, 1) == 1 && host_ms == 15);              /* bekleyen yok: hemen */
    CHECK(sys_read(fd, &st, 0) == 0);

    /* parcalama: 40 ucgen = 320 bayt -> 120 + 120 + 80; komutlar bolunmez */
    for (uint32_t i = 0; i < sizeof big; i++) {
        big[i] = (i % 8 == 0) ? GPU_OP_TRI : (uint8_t)(i / 8);
    }
    gfx_reset();
    CHECK(sys_write(fd, big, sizeof big) == (int)sizeof big);
    CHECK(gfx_frames == 3 && gfx_max_frame == 120 && gfx_len == sizeof big);
    CHECK(memcmp(gfx_log, big, sizeof big) == 0);

    /* FIFO yaridan fazla doluyken beklenir, o sirada gonderilmez */
    gfx_reset();
    gfx_half_polls = 5;
    host_ms = 0;
    CHECK(sys_write(fd, ok1, sizeof ok1) == (int)sizeof ok1);
    CHECK(host_ms == 5 && gfx_sent_while_half == 0 && gfx_frames == 1);

    /* FPGA cevap vermiyor: zaman asimi */
    gfx_reset();
    gfx_stuck = 1;
    host_ms = 0;
    CHECK(sys_write(fd, ok1, sizeof ok1) == -E_IO && gfx_frames == 0);
    CHECK(host_ms == GFX_TIMEOUT_MS);
    host_ms = 0;
    CHECK(sys_read(fd, &st, 1) == -E_IO && host_ms == GFX_TIMEOUT_MS);
    gfx_stuck = 0;

    /* kapaninca metin moduna doner ve yeniden acilabilir */
    gfx_reset();
    CHECK(sys_close(fd) == 0 && gfxdev_owner() == -1);
    CHECK(gfx_frames == 1 && gfx_len == 2 && gfx_log[0] == GPU_OP_GFX_MODE && gfx_log[1] == GFX_MODE_TEXT);
    CHECK(sys_close(fd) == -E_BADF && gfx_frames == 1);
    fd = sys_open("/dev/gfx", O_WRONLY);
    CHECK(fd >= 0 && sys_read(fd, &st, 1) == -E_BADF);
    CHECK(sys_close(fd) == 0);

    /* gorev sifirlaninca acik kalan aygit birakilir */
    fd = sys_open("/dev/gfx", O_RDWR);
    CHECK(fd >= 0 && gfxdev_owner() == T);
    vfs_task_reset(T, CONSOLE_PATH);
    CHECK(gfxdev_owner() == -1);

    CHECK(gfx_packet_len(ok1, 0) == -E_INVAL && gfx_packet_len(ok1, 1) == -E_INVAL && gfx_packet_len(ok1, 2) == 2);
    CHECK(ex("ls /dev") == 0 && says("gfx"));
}

/* cube_main'in gonderdiklerini bagimsiz olarak yeniden uretir ve karsilastirir. */
static float sim_wrap(float a)
{
    if (a > 3.14159265f) {
        a -= 6.28318531f;
    } else if (a < -3.14159265f) {
        a += 6.28318531f;
    }
    return a;
}

static void test_main(void)
{
    static const uint8_t mode2[] = { GPU_OP_GFX_MODE, GFX_MODE_OVERLAY };
    static const uint8_t mode0[] = { GPU_OP_GFX_MODE, GFX_MODE_TEXT };
    static char many[200];
    uint8_t  want[1024];
    uint32_t wn = 0;
    float ax = 0.5f, ay = 0.6f;

    printf("cube: ana dongu\n");

    /* Tuslar: kare 1; [sol x3: Y hizi 0,03 -> 0; asagi x2: X hizi 0,02 -> 0]; kare 2, 3
     * (ayni: donme durdu); [yukari: X hizi 0,01; w: tel kafes]; kare 4; q */
    boot();
    keys = K_LEFT K_LEFT K_LEFT K_DOWN K_DOWN K_WAIT K_WAIT K_UP "w" K_WAIT "q";
    CHECK(cube_main(0) == 0);
    memcpy(want + wn, mode2, 2); wn += 2;
    wn += cube_build(ax, ay, 0, want + wn);                 /* kare 1 */
    ax = sim_wrap(ax + 0.02f); ay = sim_wrap(ay + 0.03f);   /* tuslar acidan SONRA islenir */
    wn += cube_build(ax, ay, 0, want + wn);                 /* kare 2 */
    {
        float wx = 0.02f - 0.01f - 0.01f;
        float wy = 0.03f - 0.01f - 0.01f - 0.01f;

        ax = sim_wrap(ax + wx); ay = sim_wrap(ay + wy);
        wn += cube_build(ax, ay, 0, want + wn);             /* kare 3 */
        ax = sim_wrap(ax + wx); ay = sim_wrap(ay + wy);
        wx += 0.01f;
        wn += cube_build(ax, ay, 1, want + wn);             /* kare 4: tel kafes */
    }
    memcpy(want + wn, mode0, 2); wn += 2;
    CHECK(gfx_len == wn && memcmp(gfx_log, want, wn) == 0);
    CHECK(gfx_frames == 6 && gfxdev_owner() == -1);
    CHECK(says("\x1b[?25l") && says("q: cikis") && says("\x1b[?25h"));
    CHECK(strcmp(row(0), "") == 0 && cur_x == 0 && cur_y == 0);     /* cikista ekran temiz */
    CHECK(n_bad == 0);

    /* Baslik satiri calisirken ekranda (cikistan once): tuslar bitince dosya sonu gelir ama
     * ekran yine temizlenir; bu yuzden ham ciktiya bakilir */
    CHECK(says("\x1b[1;2Hcube"));

    /* FPS: sahte surucude her kare 16 ms surer -> 63 karede 1008 ms -> 62 */
    boot();
    memset(many, K_WAIT[0], 130);
    many[130] = 'q';
    many[131] = '\0';
    keys = many;
    CHECK(cube_main(0) == 0);
    CHECK(says("\x1b[1;72HFPS: 62  ") && host_ms == 131 * 16);
    CHECK(gfx_frames == 1 + 131 + 1);

    /* Hiz siniri: 30 kez yukari -> X hizi 0,20'de kalir */
    boot();
    {
        static char k[64];

        memset(k, K_UP[0], 30);
        strcpy(k + 30, K_WAIT K_WAIT "q");
        keys = k;
        CHECK(cube_main(0) == 0);
        wn = 2;
        ax = 0.5f; ay = 0.6f;
        wn += cube_build(ax, ay, 0, want + wn);
        ax = sim_wrap(ax + 0.02f); ay = sim_wrap(ay + 0.03f);
        wn += cube_build(ax, ay, 0, want + wn);
        ax = sim_wrap(ax + CUBE_SPEED_MAX); ay = sim_wrap(ay + 0.03f);
        wn += cube_build(ax, ay, 0, want + wn);
        memcpy(want + wn, mode0, 2); wn += 2;
        CHECK(gfx_len == wn && memcmp(gfx_log, want, wn) == 0);
    }

    /* Cikis tuslari */
    {
        static const char *const quit_keys[] = { "q", "Q", K_ESC, K_CTRLC, K_CTRLQ, "" };

        for (uint32_t i = 0; i < sizeof quit_keys / sizeof quit_keys[0]; i++) {
            boot();
            keys = quit_keys[i];
            CHECK(cube_main(1) == 0 && gfx_frames == 3 && gfxdev_owner() == -1);
            CHECK(gfx_log[2] == GPU_OP_GFX_CLEAR && gfx_log[4] == GPU_OP_LINE);    /* -w: tel kafes */
        }
    }

    /* FPGA cevap vermiyor: hata doner, aygit kapanir, ekran geri gelir */
    boot();
    gfx_stuck = 1;
    keys = "q";
    CHECK(cube_main(0) == -E_IO && gfxdev_owner() == -1);
    CHECK(says("\x1b[?25h") && cur_x == 0 && cur_y == 0);

    /* /dev/gfx baska biri tarafindan acik: ekrana dokunmadan doner */
    boot();
    CHECK(gfxdev_open(5) == 0);
    cap_reset();
    CHECK(cube_main(0) == -E_BUSY && cap_len == 0 && gfx_frames == 0);
    gfxdev_close(5);
}

static void test_shell_cube(void)
{
    printf("shell: cube\n");
    boot();
    CHECK(ex("rm /etc/rc") == 0);
    session("cube\n" K_WAIT K_WAIT "q" "echo bitti\n");
    CHECK(strcmp(row(0), "termos:/home$ echo bitti") == 0 && strcmp(row(1), "bitti") == 0);
    CHECK(strcmp(cur_row(), "termos:/home$") == 0);
    CHECK(gfx_frames == 1 + 3 + 1 && gfx_log[2 + 2] == GPU_OP_TRI);
    gfx_reset();
    session("cube -w\n" "q");
    CHECK(gfx_frames == 3 && gfx_log[4] == GPU_OP_LINE);
    gfx_reset();
    CHECK(ex("cube -x") == -E_INVAL && says("kullanim: cube [-w]") && gfx_frames == 0);
    CHECK(ex("cube -w -w") == -E_INVAL && gfx_frames == 0);
    CHECK(ex("cube > /home/c.txt") == -E_INVAL && says("yalnizca klavyeden") && gfx_frames == 0);
    put_file("/c.sh", "cube\necho surdu\n");
    CHECK(ex("sh /c.sh") == 0 && says("/c.sh:1: cube: yalnizca klavyeden") && says("surdu\n") && gfx_frames == 0);
    CHECK(file_is("/c.sh", "cube\necho surdu\n") && exists("/home/c.txt"));
    CHECK(ex("help cube") == 0 && says("tel kafes"));
    gfx_stuck = 1;
    keys = "";
    CHECK(ex("cube") == -E_IO && says("/dev/gfx"));
    gfx_stuck = 0;
    CHECK(gfxdev_owner() == -1 && n_bad == 0 && termfs_check() == 0);
}

int main(void)
{
    setvbuf(stdout, 0, _IONBF, 0);
    test_math();
    test_project();
    test_build();
    test_gfxdev();
    test_main();
    test_shell_cube();
    printf("%d kontrol, %d hata\n%s: test_cube\n", checks, failures, failures == 0 ? "PASS" : "FAIL");
    return failures == 0 ? 0 : 1;
}
