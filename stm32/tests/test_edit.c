/*
 * test_edit.c — metin editorunun (apps/edit.c) PC testleri
 *
 * Editor gercek dosya sistemi ve gercek ANSI konsoluyla calistirilir
 * (host_env.h). Her testte bir tus dizisi verilir; tuslar bitince editor
 * ekrana dokunmadan doner ve 80x30 sahte ekranin icerigi, imlecin yeri ve
 * dosyanin diskteki hali denetlenir.
 *
 * Ekran satirlari (0'dan): 0 baslik, 1..28 metin, 29 kisayol / ileti.
 *
 * Calistirma: stm32 klasorunde "make test".
 */
#include "host_env.h"
#include "edit.h"

/* Editoru bos bir ekranda calistirir. */
static int ed(const char *path, const char *k)
{
    cap_reset();
    console_init(&con, &scr_ops);
    keys = k;
    return edit_main(path);
}

/* Ekranin y. satiri, sagdaki bosluklar atilmis. */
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

static int title_has(const char *s)     { return strstr(row(0), s) != 0; }
static int status_has(const char *s)    { return strstr(row(29), s) != 0; }
static int at(int x, int y)             { return cur_x == x && cur_y == y; }

/* Ekran hic kaymadi, disina yazilmadi, cubuklar yerinde. */
static int screen_ok(void)
{
    return n_scroll == 0 && n_bad == 0 && title_has(" edit: ") && row(29)[0] == ' ' && row(29)[1] != '\0';
}

static void test_basic(void)
{
    printf("yeni dosya, yazma, kaydetme\n");
    boot();
    n_scroll = 0;
    CHECK(ex("cd /home") == 0);
    CHECK(ed("yeni.txt", "") == 0);
    CHECK(title_has(" edit: yeni.txt") && !title_has("[degisti]") && title_has("satir 1/1  sutun 1"));
    CHECK(status_has("Yeni dosya") && at(0, 1) && screen_ok());
    CHECK(strlen(row(0)) == 80 - 1);                    /* baslik butun satiri kaplar (son karakter bosluk) */

    CHECK(ed("yeni.txt", "merhaba") == 0);
    CHECK(strcmp(row(1), "merhaba") == 0 && at(7, 1));
    CHECK(title_has("yeni.txt  [degisti]") && title_has("satir 1/1  sutun 8"));
    CHECK(status_has("Ctrl+S kaydet") && !exists("/home/yeni.txt") && screen_ok());

    CHECK(ed("yeni.txt", "merhaba" K_CTRLS) == 0);
    CHECK(file_is("/home/yeni.txt", "merhaba\n"));      /* sona satir sonu eklenir */
    CHECK(status_has("Kaydedildi, bayt: 8") && !title_has("[degisti]") && title_has("satir 1/2"));
    CHECK(at(7, 1) && screen_ok());

    CHECK(ed("yeni.txt", "x") == 0 && status_has("Ctrl+S kaydet"));    /* ileti sonraki tusta silinir */

    /* var olan dosya: yuklenir, eklenir, kaydedilir, cikilir */
    CHECK(ed("yeni.txt", "") == 0 && strcmp(row(1), "merhaba") == 0 && status_has("Ctrl+S") && at(0, 1));
    CHECK(ed("yeni.txt", K_END " dunya\nikinci" K_CTRLS K_CTRLQ) == 0);
    CHECK(file_is("/home/yeni.txt", "merhaba dunya\nikinci\n"));
    CHECK(strcmp(row(0), "") == 0 && strcmp(row(1), "") == 0 && strcmp(row(29), "") == 0 && at(0, 0));
    CHECK(n_scroll == 0 && n_bad == 0);

    /* kaydetmeden cikilan degisiklik diske gitmez */
    CHECK(ed("yeni.txt", "SILINECEK" K_CTRLQ "h") == 0);
    CHECK(file_is("/home/yeni.txt", "merhaba dunya\nikinci\n"));
    /* zaten satir sonuyla biten dosyaya ikincisi eklenmez */
    CHECK(ed("yeni.txt", "A" K_CTRLS K_CTRLQ) == 0 && file_is("/home/yeni.txt", "Amerhaba dunya\nikinci\n"));
    /* bos dosya bos kaydedilir */
    CHECK(ed("bos.txt", "a" K_BS K_CTRLS K_CTRLQ) == 0 && file_is("/home/bos.txt", ""));
    CHECK(termfs_check() == 0);
}

static void test_navigation(void)
{
    printf("imlec ve duzenleme\n");
    boot();
    put_file("/n.txt", "bir\niki uzun satir\n\nson");
#define F "/n.txt"
    CHECK(ed(F, "") == 0);
    CHECK(strcmp(row(1), "bir") == 0 && strcmp(row(2), "iki uzun satir") == 0 && strcmp(row(3), "") == 0
          && strcmp(row(4), "son") == 0 && strcmp(row(5), "") == 0 && title_has("satir 1/4"));
    CHECK(ed(F, K_DOWN K_END) == 0 && at(14, 2) && title_has("satir 2/4  sutun 15"));
    CHECK(ed(F, K_DOWN K_END K_DOWN) == 0 && at(0, 3));                 /* kisa satirda satir sonuna */
    CHECK(ed(F, K_DOWN K_END K_DOWN K_DOWN) == 0 && at(3, 4));
    CHECK(ed(F, K_DOWN K_END K_DOWN K_DOWN K_UP K_UP) == 0 && at(14, 2));       /* hedef sutun korunur */
    CHECK(ed(F, K_DOWN K_END K_LEFT K_UP K_DOWN) == 0 && at(13, 2));            /* yatay hareket hedefi degistirir */
    CHECK(ed(F, K_DOWN K_END K_DOWN K_LEFT) == 0 && at(14, 2));                 /* satir basindan sola: ust satirin sonu */
    CHECK(ed(F, K_DOWN K_END K_UP K_LEFT K_DOWN) == 0 && at(2, 2));
    CHECK(ed(F, K_UP K_LEFT K_HOME) == 0 && at(0, 1));                  /* sinirlarda etkisiz */
    CHECK(ed(F, K_RIGHT K_RIGHT K_UP) == 0 && at(2, 1));                /* ilk satirda Yukari yerinde kalir */
    CHECK(ed(F, K_DOWN K_DOWN K_DOWN K_DOWN K_DOWN K_END K_RIGHT K_END) == 0 && at(3, 4));
    CHECK(ed(F, K_RIGHT K_RIGHT K_RIGHT) == 0 && at(3, 1));
    CHECK(ed(F, K_RIGHT K_RIGHT K_RIGHT K_RIGHT) == 0 && at(0, 2));     /* satir sonundan alt satira */
    CHECK(ed(F, K_RIGHT K_RIGHT K_RIGHT K_RIGHT K_LEFT) == 0 && at(3, 1));
    CHECK(ed(F, K_DOWN K_RIGHT K_RIGHT K_END K_HOME) == 0 && at(0, 2));
    CHECK(ed(F, K_PGDN) == 0 && at(0, 4) && ed(F, K_PGDN K_PGUP) == 0 && at(0, 1));
    CHECK(!title_has("[degisti]"));                                     /* gezinmek dosyayi degistirmez */

    /* araya ekleme */
    CHECK(ed(F, K_DOWN K_RIGHT K_RIGHT K_RIGHT K_RIGHT "COK ") == 0);
    CHECK(strcmp(row(2), "iki COK uzun satir") == 0 && at(8, 2) && title_has("[degisti]"));
    /* Enter satiri boler; alttakiler asagi kayar */
    CHECK(ed(F, K_DOWN K_RIGHT K_RIGHT K_RIGHT "\n") == 0);
    CHECK(strcmp(row(2), "iki") == 0 && strcmp(row(3), " uzun satir") == 0 && strcmp(row(4), "") == 0
          && strcmp(row(5), "son") == 0 && at(0, 3) && title_has("satir 3/5"));
    /* satir basinda Backspace ust satirla birlestirir */
    CHECK(ed(F, K_DOWN K_RIGHT K_RIGHT K_RIGHT "\n" K_BS) == 0);
    CHECK(strcmp(row(2), "iki uzun satir") == 0 && strcmp(row(3), "") == 0 && strcmp(row(4), "son") == 0
          && strcmp(row(5), "") == 0 && at(3, 2) && title_has("satir 2/4"));
    /* satir sonunda Delete alt satiri yukari ceker */
    CHECK(ed(F, K_END K_DEL) == 0);
    CHECK(strcmp(row(1), "biriki uzun satir") == 0 && strcmp(row(2), "") == 0 && strcmp(row(3), "son") == 0
          && strcmp(row(4), "") == 0 && at(3, 1));
    CHECK(ed(F, K_RIGHT K_BS) == 0 && strcmp(row(1), "ir") == 0 && at(0, 1) && title_has("[degisti]"));
    CHECK(ed(F, K_RIGHT K_DEL) == 0 && strcmp(row(1), "br") == 0 && at(1, 1) && title_has("[degisti]"));
    /* dosya basinda Backspace, sonunda Delete: hicbir sey olmaz */
    CHECK(ed(F, K_BS K_PGDN K_END K_DEL) == 0 && !title_has("[degisti]") && strcmp(row(4), "son") == 0);
    /* son satir silinince ekrandaki eski yazi kalmaz */
    CHECK(ed(F, K_PGDN K_END K_BS K_BS K_BS K_BS) == 0 && strcmp(row(3), "") == 0 && strcmp(row(4), "") == 0
          && at(0, 3) && title_has("satir 3/3"));
    /* Tab: 4'un katina kadar bosluk */
    CHECK(ed(F, "\t") == 0 && strcmp(row(1), "    bir") == 0 && at(4, 1));
    CHECK(ed(F, K_RIGHT "\tX") == 0 && strcmp(row(1), "b   Xir") == 0 && at(5, 1));
    /* bilinmeyen tuslar yok sayilir */
    CHECK(ed(F, "\x7f\x01\x1b") == 0 && !title_has("[degisti]") && strcmp(row(1), "bir") == 0);
    /* duzenlemelerin hepsi diske dogru gider */
    CHECK(ed(F, K_DOWN K_RIGHT K_RIGHT K_RIGHT "\n" K_DOWN K_DOWN K_END "!" K_PGUP K_HOME K_DEL K_CTRLS) == 0);
    CHECK(file_is(F, "ir\niki\n uzun satir\n\nson!\n"));
#undef F
    /* kisalan dosya diskte de kisalir */
    put_file("/k.txt", "uzun bir icerik\nikinci satir\n");
    CHECK(ed("/k.txt", K_DOWN K_HOME K_BS K_BS K_BS K_BS K_BS K_BS K_BS K_DEL K_DEL K_DEL K_DEL K_DEL K_DEL K_DEL K_CTRLS) == 0);
    CHECK(file_is("/k.txt", "uzun bir satir\n"));
    /* gosterilemeyen baytlar nokta olarak gorunur ama dosyada korunur */
    put_file("/g.txt", "a\tb\rc\n");
    CHECK(ed("/g.txt", K_END "!" K_CTRLS) == 0 && strcmp(row(1), "a.b.c!") == 0);
    CHECK(file_is("/g.txt", "a\tb\rc!\n"));
    CHECK(screen_ok() && termfs_check() == 0);
}

static void test_scroll(void)
{
    static char body[60 * 9];
    char keys_buf[200];
    int n = 0;

    printf("dikey ve yatay kaydirma\n");
    boot();
    n_scroll = 0;
    for (int i = 1; i <= 60; i++) {
        n += sprintf(body + n, i < 60 ? "satir %02d\n" : "satir %02d", i);
    }
    put_file("/u.txt", body);
#define F "/u.txt"
    CHECK(ed(F, "") == 0 && strcmp(row(1), "satir 01") == 0 && strcmp(row(28), "satir 28") == 0
          && title_has("satir 1/60") && screen_ok());
    CHECK(ed(F, K_PGDN) == 0 && at(0, 28) && strcmp(row(1), "satir 01") == 0 && title_has("satir 28/60"));
    CHECK(ed(F, K_PGDN K_DOWN) == 0 && at(0, 28) && strcmp(row(1), "satir 02") == 0
          && strcmp(row(28), "satir 29") == 0 && title_has("satir 29/60") && screen_ok());
    CHECK(ed(F, K_PGDN K_PGDN K_PGDN K_PGDN K_DOWN K_DOWN) == 0);       /* dosya sonu */
    CHECK(at(0, 28) && strcmp(row(1), "satir 33") == 0 && strcmp(row(28), "satir 60") == 0
          && title_has("satir 60/60") && screen_ok());
    CHECK(ed(F, K_PGDN K_PGDN K_PGDN K_PGUP K_PGUP K_PGUP K_PGUP) == 0);
    CHECK(at(0, 1) && strcmp(row(1), "satir 01") == 0 && strcmp(row(28), "satir 28") == 0);
    CHECK(ed(F, K_PGDN K_PGDN K_PGUP K_UP) == 0);                       /* 55 -> 28 -> 27: ust kenardan yukari */
    CHECK(at(0, 1) && strcmp(row(1), "satir 27") == 0 && strcmp(row(28), "satir 54") == 0 && screen_ok());
    /* en alt satirda Enter: goruntu bir satir kayar */
    CHECK(ed(F, K_PGDN K_END "\nYENI") == 0);
    CHECK(at(4, 28) && strcmp(row(28), "YENI") == 0 && strcmp(row(27), "satir 28") == 0
          && strcmp(row(1), "satir 02") == 0 && title_has("satir 29/61") && screen_ok());
    /* en ust satirda Backspace ile yukari birlesme: goruntu geri kayar */
    CHECK(ed(F, K_PGDN K_PGDN K_PGUP K_BS) == 0);
    CHECK(strcmp(row(1), "satir 27satir 28") == 0 && at(8, 1) && strcmp(row(28), "satir 55") == 0 && screen_ok());
#undef F

    /* yatay: 200 karakterlik satir */
    n = 0;
    for (int i = 0; i < 200; i++) {
        body[n++] = (char)('0' + i % 10);
    }
    strcpy(body + n, "\nkisa\n");
    put_file("/y.txt", body);
#define F "/y.txt"
    CHECK(ed(F, "") == 0 && strlen(row(1)) == 80 && strncmp(row(1), "0123456789", 10) == 0
          && strcmp(row(2), "kisa") == 0 && screen_ok());
    CHECK(ed(F, K_END) == 0);                           /* sutun 200: goruntu 140'tan baslar */
    CHECK(at(60, 1) && strlen(row(1)) == 60 && row(1)[0] == '0' && row(1)[59] == '9' && strcmp(row(2), "") == 0);
    CHECK(title_has("sutun 201") && screen_ok());
    CHECK(ed(F, K_END K_HOME) == 0 && at(0, 1) && strlen(row(1)) == 80 && strcmp(row(2), "kisa") == 0);
    CHECK(ed(F, K_END K_DOWN) == 0 && at(4, 2) && strcmp(row(2), "kisa") == 0 && strlen(row(1)) == 80);
    memset(keys_buf, 0, sizeof keys_buf);
    for (int i = 0; i < 79; i++) {
        strcat(keys_buf, K_RIGHT);
    }
    CHECK(ed(F, keys_buf) == 0 && at(79, 1) && strlen(row(1)) == 80);           /* son sutun: henuz kaymaz */
    strcat(keys_buf, K_RIGHT);
    CHECK(ed(F, keys_buf) == 0 && at(60, 1) && row(1)[0] == '0' && row(1)[60] == '0' && strlen(row(1)) == 80);
    strcat(keys_buf, "X");
    CHECK(ed(F, keys_buf) == 0 && at(61, 1) && row(1)[60] == 'X' && row(1)[61] == '0');
    strcat(keys_buf, K_CTRLS);
    CHECK(ed(F, keys_buf) == 0);
    {
        struct sys_stat st;

        CHECK(vfs_stat(T, F, &st) == 0 && st.size == 207);
    }
    /* yeni acilan dosya bastan gosterilir: onceki dosyanin kaydirmasi kalmaz */
    CHECK(ed("/u.txt", K_PGDN K_PGDN K_PGDN K_CTRLQ) == 0 && ed("/y.txt", K_DOWN) == 0);
    CHECK(at(0, 2) && strcmp(row(2), "kisa") == 0 && title_has("satir 2/3"));
    CHECK(ed("/y.txt", K_END K_CTRLQ) == 0 && ed("/u.txt", "") == 0);
    CHECK(at(0, 1) && strcmp(row(1), "satir 01") == 0);
    CHECK(n_scroll == 0 && n_bad == 0 && termfs_check() == 0);
#undef F
}

static void test_quit(void)
{
    printf("cikis ve kaydetme sorusu\n");
    boot();
    put_file("/q.txt", "ilk\n");
    CHECK(ed("/q.txt", K_CTRLQ) == 0 && strcmp(row(0), "") == 0 && at(0, 0));   /* degismediyse sormaz */
    CHECK(ed("/q.txt", K_RIGHT K_CTRLQ) == 0 && strcmp(row(0), "") == 0);

    CHECK(ed("/q.txt", "X" K_CTRLQ) == 0);                                      /* soru alt satirda */
    CHECK(status_has("Kaydedilmedi") && status_has("e: evet") && strcmp(row(1), "Xilk") == 0 && screen_ok());
    CHECK(ed("/q.txt", "X" K_CTRLQ "zZ5\n") == 0 && status_has("Kaydedilmedi"));        /* baska tuslar beklenir */
    CHECK(ed("/q.txt", "X" K_CTRLQ "h") == 0 && strcmp(row(0), "") == 0 && file_is("/q.txt", "ilk\n"));
    CHECK(ed("/q.txt", "X" K_CTRLQ "H") == 0 && strcmp(row(0), "") == 0 && file_is("/q.txt", "ilk\n"));
    CHECK(ed("/q.txt", "X" K_CTRLQ K_ESC) == 0);                                /* vazgec: editorde kalir */
    CHECK(title_has("[degisti]") && status_has("Ctrl+S kaydet") && strcmp(row(1), "Xilk") == 0 && at(1, 1));
    CHECK(ed("/q.txt", "X" K_CTRLQ K_ESC "Y" K_CTRLQ K_CTRLQ "Z") == 0 && strcmp(row(1), "XYZilk") == 0);
    CHECK(file_is("/q.txt", "ilk\n"));
    CHECK(ed("/q.txt", "X" K_CTRLQ "e") == 0 && strcmp(row(0), "") == 0 && file_is("/q.txt", "Xilk\n"));
    CHECK(ed("/q.txt", "Y" K_CTRLS K_CTRLQ) == 0 && strcmp(row(0), "") == 0 && file_is("/q.txt", "YXilk\n"));
    CHECK(ed("/q.txt", "Z" K_CTRLS "W" K_CTRLQ) == 0 && status_has("Kaydedilmedi"));   /* kayittan sonra yine degisti */
    CHECK(file_is("/q.txt", "ZYXilk\n"));

    /* "e" denir ama kaydedilemezse editorde kalinir, metin kaybolmaz */
    CHECK(ed("/proc/yeni", "onemli" K_CTRLQ "e") == 0);
    CHECK(status_has("KAYDEDILEMEDI: salt okunur") && strcmp(row(1), "onemli") == 0 && title_has("[degisti]"));
    CHECK(ed("/proc/yeni", "onemli" K_CTRLQ "e" K_CTRLQ "h") == 0 && strcmp(row(0), "") == 0);
    CHECK(n_bad == 0 && termfs_check() == 0);
}

static void test_limits(void)
{
    static char big[EDIT_CAP + 1];
    static char block[512];
    char name[32];
    struct sys_stat st;
    int fd;

    printf("hatalar ve sinirlar\n");
    boot();
    /* acilamayanlar: ekrana hic dokunulmaz */
    CHECK(ed("/home", "x") == -E_ISDIR && cap_len == 0);
    CHECK(ed("/dev/null", "x") == -E_INVAL && cap_len == 0);
    CHECK(ed("/dev/tty", "x") == -E_INVAL && cap_len == 0);
    CHECK(ed("/etc/rc/alt", "x") == -E_NOTDIR && cap_len == 0);

    /* olmayan klasorde yeni dosya: yazilir ama kaydedilemez */
    CHECK(ed("/yok/a.txt", "metin" K_CTRLS) == 0);
    CHECK(status_has("KAYDEDILEMEDI: boyle bir dosya ya da klasor yok") && title_has("[degisti]"));
    /* salt okunur dosya okunur, kaydedilemez */
    CHECK(ed("/proc/fs", "") == 0 && strcmp(row(1), "DISK") == 0);
    CHECK(ed("/proc/fs", "x" K_CTRLS) == 0 && status_has("KAYDEDILEMEDI: salt okunur") && title_has("[degisti]"));

    /* tampon siniri: 6144 bayt */
    for (uint32_t i = 0; i < EDIT_CAP; i++) {
        big[i] = (i % 64 == 63) ? '\n' : 'x';
    }
    big[EDIT_CAP - 1] = 'z';                            /* satir sonuyla bitmeyen dolu dosya */
    fd = vfs_open(T, "/dolu.txt", O_WRONLY | O_CREAT);
    CHECK(vfs_write(T, fd, big, EDIT_CAP) == (int)EDIT_CAP && vfs_close(T, fd) == 0);
    CHECK(ed("/dolu.txt", "y") == 0);
    CHECK(status_has("Dosya dolu") && !title_has("[degisti]") && row(1)[0] == 'x' && at(0, 1));
    CHECK(ed("/dolu.txt", "\n") == 0 && status_has("Dosya dolu") && at(0, 1) && title_has("satir 1/96"));
    CHECK(ed("/dolu.txt", "\t") == 0 && status_has("Dosya dolu") && at(0, 1));
    CHECK(ed("/dolu.txt", K_DEL "y") == 0 && !status_has("Dosya dolu") && row(1)[0] == 'y' && title_has("[degisti]"));
    CHECK(ed("/dolu.txt", K_DEL K_DEL "\t") == 0 && status_has("Dosya dolu") && at(2, 1));     /* Tab sigdigi kadar */
    CHECK(ed("/dolu.txt", K_DEL "y" K_CTRLS) == 0 && status_has("Kaydedildi, bayt: 6144"));     /* satir sonu eklenemez */
    CHECK(vfs_stat(T, "/dolu.txt", &st) == 0 && st.size == EDIT_CAP);
    CHECK(ed("/dolu.txt", K_PGDN K_PGDN K_PGDN K_PGDN) == 0 && title_has("satir 96/96") && at(0, 28));
    CHECK(ed("/dolu.txt", K_DEL K_PGDN K_PGDN K_PGDN K_PGDN K_END "!" K_CTRLS) == 0);
    CHECK(vfs_stat(T, "/dolu.txt", &st) == 0 && st.size == EDIT_CAP);

    /* dolu diskte kaydetme: hata iletisi, metin tamponda kalir */
    boot();
    put_file("/kucuk.txt", "az\n");
    memset(block, 'k', sizeof block);
    for (int i = 0; ; i++) {
        snprintf(name, sizeof name, "/dolgu%d", i);
        fd = vfs_open(T, name, O_WRONLY | O_CREAT);
        if (fd < 0) {
            break;
        }
        for (int j = 0; j < 12; j++) {
            if (vfs_write(T, fd, block, 512) != 512) {
                j = 99;
            }
        }
        (void)vfs_close(T, fd);
        if (vfs_stat(T, name, &st) == 0 && st.size < 12 * 512) {
            break;                                      /* disk doldu */
        }
    }
    memset(big, 'm', 600);
    big[600] = '\0';
    strcat(big, K_CTRLS);
    CHECK(ed("/kucuk.txt", big) == 0);
    CHECK(status_has("KAYDEDILEMEDI: diskte yer kalmadi") && title_has("[degisti]") && row(1)[0] == 'm');
    CHECK(termfs_check() == 0);
    /* bilinen sinir: kayit O_TRUNC ile basladigi icin diskteki eski icerik gitti, yarim yazildi */
    CHECK(vfs_stat(T, "/kucuk.txt", &st) == 0 && st.size < 603);
    CHECK(ex("rm /dolgu0 /kucuk.txt") == 0);            /* yer acilinca ayni tuslar kaydedilir */
    CHECK(ed("/kucuk.txt", big) == 0 && status_has("Kaydedildi, bayt: 601") && !title_has("[degisti]"));
    CHECK(vfs_stat(T, "/kucuk.txt", &st) == 0 && st.size == 601 && termfs_check() == 0);
    CHECK(n_bad == 0);
}

static void test_from_shell(void)
{
    printf("shell'den edit\n");
    boot();
    CHECK(ex("rm /etc/rc") == 0);
    session("edit not.txt\nselam" K_CTRLS K_CTRLQ "cat not.txt\n");
    CHECK(file_is("/home/not.txt", "selam\n"));
    CHECK(strcmp(row(0), "termos:/home$ cat not.txt") == 0 && strcmp(row(1), "selam") == 0
          && strcmp(cur_row(), "termos:/home$") == 0);                  /* cikista ekran temiz, shell surer */
    session("edit not.txt\n" K_DOWN "ikinci" K_CTRLQ "e" "edit not.txt\n" K_CTRLQ "ls\n");
    CHECK(file_is("/home/not.txt", "selam\nikinci\n") && says("not.txt"));
    CHECK(ex("edit") == -E_INVAL && says("kullanim: edit dosya"));
    CHECK(ex("edit /home") == -E_ISDIR && says("/home: bu bir klasor"));
    CHECK(ex("edit /home/not.txt > /home/x") == -E_INVAL && says("yalnizca klavyeden"));
    put_file("/e.sh", "edit /home/not.txt\necho surdu\n");
    CHECK(ex("sh /e.sh") == 0 && says("yalnizca klavyeden") && says("surdu\n"));
    CHECK(ex("help edit") == 0 && says("Ctrl+S"));
    CHECK(n_bad == 0 && termfs_check() == 0);
}

int main(void)
{
    setvbuf(stdout, 0, _IONBF, 0);
    test_basic();
    test_navigation();
    test_scroll();
    test_quit();
    test_limits();
    test_from_shell();
    printf("%d kontrol, %d hata\n%s: test_edit\n", checks, failures, failures == 0 ? "PASS" : "FAIL");
    return failures == 0 ? 0 : 1;
}
