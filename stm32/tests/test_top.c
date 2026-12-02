/*
 * test_top.c — top, reboot ve panic komutlarinin PC testleri
 *
 * top gercek VFS + gercek ANSI konsoluyla calistirilir (host_env.h). /proc/tasks
 * sahte bir metindir; K_WAIT "tusu" bir saniyelik zaman asimini temsil eder ve
 * her zaman asiminda sahte gorev tablosu bir sonraki kareye gecer. Ekrandaki
 * satirlar denetlenir.
 *
 * Ekran satirlari (0'dan): 0 baslik, 2 sutun adlari, 3..10 gorevler, 12 ozet.
 *
 * Calistirma: stm32 klasorunde "make test".
 */
#include "host_env.h"
#include "top.h"

#define HEAD "NO  AD            DURUM     ONC  YIGIN        CPU(ms)\n"

/* kare 0: acilistan beri; kare 1: 1 sn sonra; kare 2: bir gorev bitti, biri basladi */
static const char *const frames[] = {
    HEAD
    " 0  idle          hazir       0     72/512         9000\n"
    " 1  klavye        bekliyor    3     96/1024         500\n"
    " 3  sync          uyuyor      2     96/2048           0\n"
    " 4  shell         calisiyor   2    800/2048         500\n",

    HEAD
    " 0  idle          hazir       0     72/512         9750\n"
    " 1  klavye        bekliyor    3     96/1024         550\n"
    " 3  sync          uyuyor      2     96/2048           0\n"
    " 4  shell         calisiyor   2    808/2048         700\n",

    /* kare 2: klavye bitti, ayni yuvada (1) yeni bir gorev: sayaci eskisinden KUCUK */
    HEAD
    " 0  idle          hazir       0     72/512         9750\n"
    " 1  is            calisiyor   1    100/1024         100\n"
    " 4  shell         calisiyor   2    808/2048         800\n",

    /* kare 3: hicbir sey degismedi */
    HEAD
    " 0  idle          hazir       0     72/512         9750\n"
    " 1  is            calisiyor   1    100/1024         100\n"
    " 4  shell         calisiyor   2    808/2048         800\n",

    /* kare 4: yuva 1 bos */
    HEAD
    " 0  idle          hazir       0     72/512         9750\n"
    " 4  shell         calisiyor   2    808/2048         800\n",

    /* kare 5: yuva 1'de yine yeni bir gorev, sayaci eskisinden BUYUK: yine sifirdan sayilmali */
    HEAD
    " 0  idle          hazir       0     72/512         9750\n"
    " 1  yeni          calisiyor   1    100/1024         150\n"
    " 4  shell         calisiyor   2    808/2048         900\n",
};
static uint32_t frame;

static void next_frame(void)
{
    if (frame + 1 < sizeof frames / sizeof frames[0]) {
        frame++;
    }
    proc_text[0] = frames[frame];
}

static int run_top(const char *k)
{
    cap_reset();
    console_init(&con, &scr_ops);
    frame = 0;
    proc_text[0] = frames[0];
    on_wait = next_frame;
    host_ms = 3725000;                  /* 1:02:05 */
    keys = k;
    return top_main();
}

static const char *row(int y)
{
    static char text[4][CON_COLS + 1];
    static int  which;
    char *out = text[which++ & 3];
    int n = CON_COLS;

    memcpy(out, scr[y], CON_COLS);
    while (n > 0 && out[n - 1] == ' ') {
        n--;
    }
    out[n] = '\0';
    return out;
}

static int has(int y, const char *s)    { return strstr(row(y), s) != 0; }

static void test_frames(void)
{
    printf("top: kareler ve %%CPU\n");
    boot();
    n_scroll = 0;

    /* ilk kare: acilistan beri ortalama (9000 / 500 / 0 / 500 = %90 / 5 / 0 / 5) */
    CHECK(run_top("") == 0);
    CHECK(has(0, " top   calisma suresi 1:02:05   yenileme 1 sn") && has(0, "q: cikis"));
    CHECK(strlen(row(0)) == 79);
    CHECK(strcmp(row(2), " NO  AD              DURUM       ONC  YIGIN         %CPU") == 0);
    CHECK(strcmp(row(3), "  0  idle            hazir         0  72/512       90.0  ##################") == 0);
    CHECK(strcmp(row(4), "  1  klavye          bekliyor      3  96/1024       5.0  #") == 0);
    CHECK(strcmp(row(5), "  3  sync            uyuyor        2  96/2048       0.0") == 0);
    CHECK(strcmp(row(6), "  4  shell           calisiyor     2  800/2048      5.0  #") == 0);
    CHECK(strcmp(row(7), "") == 0 && strcmp(row(10), "") == 0 && strcmp(row(11), "") == 0);
    CHECK(strcmp(row(12), " gorev: 4   islemci mesgul: % 10.0   (kalan: idle)") == 0);
    CHECK(strcmp(row(13), "") == 0 && n_scroll == 0 && n_bad == 0);
    CHECK(strstr(cap, "\x1b[?25l") != 0);                               /* imlec gizlendi */

    /* 1 sn sonra: yalnizca FARK sayilir (750 / 50 / 0 / 200 = %75 / 5 / 0 / 20) */
    CHECK(run_top(K_WAIT) == 0);
    CHECK(has(0, "calisma suresi 1:02:06"));
    CHECK(strcmp(row(3), "  0  idle            hazir         0  72/512       75.0  ###############") == 0);
    CHECK(strcmp(row(4), "  1  klavye          bekliyor      3  96/1024       5.0  #") == 0);
    CHECK(strcmp(row(5), "  3  sync            uyuyor        2  96/2048       0.0") == 0);
    CHECK(strcmp(row(6), "  4  shell           calisiyor     2  808/2048     20.0  ####") == 0);
    CHECK(strcmp(row(12), " gorev: 4   islemci mesgul: % 25.0   (kalan: idle)") == 0);

    /* gorev bitti, ayni yuvada yenisi basladi: eski satir silinir, yeni sayac sifirdan */
    CHECK(run_top(K_WAIT K_WAIT) == 0);
    CHECK(has(0, "calisma suresi 1:02:07"));
    CHECK(strcmp(row(3), "  0  idle            hazir         0  72/512        0.0") == 0);
    CHECK(strcmp(row(4), "  1  is              calisiyor     1  100/1024     50.0  ##########") == 0);
    CHECK(strcmp(row(5), "  4  shell           calisiyor     2  808/2048     50.0  ##########") == 0);
    CHECK(strcmp(row(6), "") == 0);
    CHECK(strcmp(row(12), " gorev: 3   islemci mesgul: %100.0   (kalan: idle)") == 0);

    /* hic degisiklik yoksa (toplam fark 0) bolme hatasi olmaz */
    CHECK(run_top(K_WAIT K_WAIT K_WAIT) == 0);
    CHECK(strcmp(row(4), "  1  is              calisiyor     1  100/1024      0.0") == 0);
    CHECK(strcmp(row(12), " gorev: 3   islemci mesgul: %  0.0   (kalan: idle)") == 0);
    CHECK(n_scroll == 0 && n_bad == 0);

    /* yuva bosalip yeniden dolunca sayac sifirdan baslar: yeni 150, shell 100 -> %60 / %40 */
    CHECK(run_top(K_WAIT K_WAIT K_WAIT K_WAIT) == 0 && has(12, " gorev: 2 ") && strcmp(row(5), "") == 0);
    CHECK(run_top(K_WAIT K_WAIT K_WAIT K_WAIT K_WAIT) == 0);
    CHECK(strcmp(row(4), "  1  yeni            calisiyor     1  100/1024     60.0  ############") == 0);
    CHECK(strcmp(row(5), "  4  shell           calisiyor     2  808/2048     40.0  ########") == 0);

    /* top yeniden baslatilinca onceki calismanin sayaclari kullanilmaz: ilk kare yine acilistan beri */
    CHECK(run_top("") == 0);
    proc_text[0] = frames[1];
    cap_reset();
    console_init(&con, &scr_ops);
    on_wait = 0;
    keys = "";
    CHECK(top_main() == 0);
    CHECK(has(3, " 88.6  #################") && has(4, "  5.0  #") && has(6, "  6.3  #"));

    /* baska bir tus beklemeden yeniler (saat ilerlemez, veri yeniden okunur) */
    CHECK(run_top("x") == 0 && has(0, "calisma suresi 1:02:05"));
    CHECK(strcmp(row(3), "  0  idle            hazir         0  72/512        0.0") == 0);

    /* 71 dakikadan uzun calismis sistem: carpma tasmamali */
    proc_text[0] = HEAD " 0  idle          hazir       0     72/512   4000000000\n"
                        " 4  shell         calisiyor   2    800/2048   200000000\n";
    cap_reset();
    console_init(&con, &scr_ops);
    on_wait = 0;
    keys = "";
    CHECK(top_main() == 0);
    CHECK(has(3, " 95.2  ###################") && has(4, "  4.7") && has(12, "mesgul: %  4.8"));

    /* bozuk satirlar atlanir */
    proc_text[0] = HEAD "bozuk satir\n 9  fazla hazir 1 1/2 5\n 8  sinirda hazir 1 1/2 5\n 2  eksik hazir\n"
                        " 3  onceliksiz hazir x 1/2 5\n 5  cpusuz hazir 1 1/2\n"
                        " 1  tek           hazir       2     10/512           40\n";
    cap_reset();
    console_init(&con, &scr_ops);
    keys = "";
    CHECK(top_main() == 0);
    CHECK(strcmp(row(3), "  1  tek             hazir         2  10/512      100.0  ####################") == 0);
    CHECK(strcmp(row(4), "") == 0 && has(12, " gorev: 1 "));

    /* uzun ad ve durum kirpilir */
    proc_text[0] = HEAD " 2  cokuzunbirgorevadi123 durumdacokuzun123   1  1/2  7\n";
    cap_reset();
    console_init(&con, &scr_ops);
    keys = "";
    CHECK(top_main() == 0);
    CHECK(strcmp(row(3), "  2  cokuzunbirgore  durumdacok    1  1/2         100.0  ####################") == 0);
}

static void test_quit(void)
{
    static const char *const quit_keys[] = { "q", "Q", K_ESC, K_CTRLC, K_CTRLQ, K_WAIT K_WAIT "q" };

    printf("top: cikis\n");
    boot();
    for (uint32_t i = 0; i < sizeof quit_keys / sizeof quit_keys[0]; i++) {
        CHECK(run_top(quit_keys[i]) == 0);
        CHECK(strcmp(row(0), "") == 0 && strcmp(row(3), "") == 0 && strcmp(row(12), "") == 0);    /* ekran temiz */
        CHECK(cur_x == 0 && cur_y == 0 && *keys == '\0');
        CHECK(strstr(cap, "\x1b[?25h") != 0);                           /* imlec geri acildi */
    }
    CHECK(run_top("ab" K_WAIT "c") == 0 && has(0, " top "));            /* bunlar cikarmaz */

    /* /proc yoksa ekrana dokunmadan hata doner */
    vfs_init();
    CHECK(vfs_mount_root(&termfs_ops, TFS_ROOT_INO) == 0);
    vfs_task_reset(T, 0);
    cap_reset();
    keys = "q";
    CHECK(top_main() == -E_NOENT && cap_len == 0);

    /* ayni durum shell'den: hata iletisi */
    CHECK(vfs_mount("/dev", &devfs_ops, DEVFS_ROOT) == 0);
    vfs_task_reset(T, CONSOLE_PATH);
    CHECK(ex("top") == -E_NOENT && says("/proc/tasks: boyle bir dosya"));
}

static void test_shell_commands(void)
{
    printf("shell: top, reboot, panic\n");
    boot();
    CHECK(ex("rm /etc/rc") == 0);
    frame = 0;
    proc_text[0] = frames[0];
    on_wait = next_frame;
    session("top\n" K_WAIT "q" "echo bitti\n");
    CHECK(strcmp(row(0), "termos:/home$ echo bitti") == 0 && strcmp(row(1), "bitti") == 0);
    CHECK(strcmp(cur_row(), "termos:/home$") == 0);
    CHECK(ex("top > /home/t.txt") == -E_INVAL && says("yalnizca klavyeden"));
    CHECK(ex("top x") == -E_INVAL && says("kullanim: top"));
    CHECK(ex("help top") == 0 && says("%CPU"));

    /* reboot: once kaydeder, sonra resetler */
    CHECK(ex("reboot") == 0 && n_sync == 1 && n_reboot == 1 && says("kaydediliyor"));
    sync_result = 1;                                    /* degisiklik yok: yine de resetlenir */
    CHECK(ex("reboot") == 0 && n_sync == 2 && n_reboot == 2);
    sync_result = -E_IO;                                /* kaydedilemedi: resetlenmez */
    CHECK(ex("reboot") == -E_IO && n_sync == 3 && n_reboot == 2 && says("kaydedilemedi"));
    sync_result = 0;
    CHECK(ex("reboot simdi") == -E_INVAL && n_reboot == 2);
    CHECK(ex("reboot > /home/r.txt") == -E_INVAL && n_reboot == 2 && n_sync == 3);

    /* panic: kaydetmeden */
    CHECK(ex("panic") == 0 && n_panic == 1 && n_sync == 3);
    CHECK(ex("panic > /home/p.txt") == -E_INVAL && n_panic == 1);

    /* betikten calismazlar: /etc/rc icindeki reboot karti kilitlerdi */
    put_file("/b.sh", "reboot\npanic\ntop\necho surdu\n");
    CHECK(ex("sh /b.sh") == 0 && says("/b.sh:1: reboot: yalnizca klavyeden") && says("/b.sh:2: panic:")
          && says("/b.sh:3: top:") && says("surdu\n"));
    CHECK(n_reboot == 2 && n_panic == 1 && n_sync == 3);
    CHECK(file_is("/b.sh", "reboot\npanic\ntop\necho surdu\n") && exists("/home/r.txt"));
    CHECK(n_bad == 0 && termfs_check() == 0);
}

static void test_poll(void)
{
    int fd;

    printf("sys_poll\n");
    boot();
    keys = "";
    CHECK(sys_poll(0, 500) == 1 && host_ms == 0);       /* sahte tty: tuslar bitince "hazir" (dosya sonu) */
    keys = K_WAIT "a";
    CHECK(sys_poll(0, 500) == 0 && host_ms == 500);     /* sure doldu */
    CHECK(sys_poll(0, 500) == 1 && host_ms == 500 && *keys == 'a');     /* tusu tuketmez */
    CHECK(sys_poll(5, 0) == -E_BADF && sys_poll(-1, 0) == -E_BADF && sys_poll(8, 0) == -E_BADF);
    keys = K_WAIT;
    fd = sys_open("/etc/motd", O_RDONLY);
    CHECK(fd >= 0 && sys_poll(fd, 500) == 1 && sys_close(fd) == 0);     /* dosya bekletmez */
    fd = sys_open("/dev/null", O_RDONLY);
    CHECK(fd >= 0 && sys_poll(fd, 500) == 1 && sys_close(fd) == 0);
    fd = sys_open("/home", O_RDONLY);
    CHECK(fd >= 0 && sys_poll(fd, 500) == 1 && sys_close(fd) == 0);
    CHECK(host_ms == 500 && *keys == K_WAIT[0]);
    fd = sys_open("/dev/tty", O_RDONLY);                /* tty'nin ikinci tanimlayicisi da bekletir */
    CHECK(fd >= 0 && sys_poll(fd, 250) == 0 && host_ms == 750 && sys_close(fd) == 0);
}

int main(void)
{
    setvbuf(stdout, 0, _IONBF, 0);
    test_frames();
    test_quit();
    test_shell_commands();
    test_poll();
    printf("%d kontrol, %d hata\n%s: test_top\n", checks, failures, failures == 0 ? "PASS" : "FAIL");
    return failures == 0 ? 0 : 1;
}
