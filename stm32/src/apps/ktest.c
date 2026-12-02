/*
 * ktest.c — cekirdek oz-testi
 *
 * Cekirdek assembly ile yazildigi icin PC'de sinanamaz; bu testler kartta,
 * gercek zamanlayiciyla calisir. Her test PASS / FAIL olarak konsola yazilir;
 * sonuclar ayrica ktest_result[] dizisinde durur (hata ayiklayiciyla okunabilir).
 * FAIL durumunda ktest_fail_line[], tutmayan kontrolun bu dosyadaki satir
 * numarasini verir (klavye testinde: 10000 + tutmayan adimin sirasi).
 *
 * Testlerin mantigi C'dedir ve cekirdegin assembly fonksiyonlarini disaridan
 * (bir uygulama gibi) cagirir. Yazmac butunlugu testi assembly gerektirdigi
 * icin kernel/ktest_regs.S'dedir.
 *
 * Simdilik acilista init gorevinin icinden bir kez calisir (main.c); shell
 * geldiginde (Asama 11) "ktest" komutu olacak. Bu kod AYRICALIKLI calisir.
 */
#include <stdint.h>
#include "drivers.h"
#include "fmt.h"
#include "kernel.h"
#include "fs_dev.h"
#include "syscall.h"
#include "termfs.h"
#include "tty.h"

#define KT_NAME_WIDTH   22
#define GFX_TEST_POLLS  2000u   /* GFX_STATUS sorgusu ~10 us surer: en fazla ~20 ms */
#define HELPER_STACK    1024
#define QUEUE_CAP_TEST  4
#define REGS_LOOPS      20000u
#define REGS_TIMEOUT_MS 3000u
#define SLICE_START_MS  10u     /* yaris gorevleri bu kadar sonra baslar */
#define SLICE_RACE_MS   100u    /* ve bu kadar sure yarisir */

#define ESC         "\x1b"
#define TXT_PASS    ESC "[32mPASS" ESC "[0m\n"
#define TXT_FAIL    ESC "[41;37mFAIL" ESC "[0m satir "

volatile uint8_t  ktest_result[KTEST_COUNT];
volatile uint32_t ktest_fail_line[KTEST_COUNT];
volatile uint32_t ktest_done;

OS_STACK_DEFINE(helper_stack_a, HELPER_STACK);
OS_STACK_DEFINE(helper_stack_b, HELPER_STACK);

static os_mutex_t        t_mutex;
static os_sem_t          t_sem;
static os_queue_t        t_queue;
static uint32_t          t_qbuf[QUEUE_CAP_TEST];
static volatile uint32_t t_flag;
static volatile uint32_t t_value;
static ktest_regs_arg_t  t_regs[2];
static volatile uint32_t t_race_start;   /* yarisin basladigi / bittigi tick */
static volatile uint32_t t_race_end;
static volatile uint32_t t_race_count[2];
static volatile uint32_t t_user[5];      /* ayricaliksiz yardimcinin olctukleri */
static uint32_t          fail_line;     /* calisan testin tutmayan satiri */

#define BAD_SYSCALL_NO  200             /* tabloda olmayan bir numara */

static inline uint32_t read_control(void)
{
    uint32_t v;

    __asm__ volatile ("mrs %0, control" : "=r" (v));
    return v;
}

/* Tabloda olmayan numarayla svc: -E_NOSYS donmeli. */
static int svc_bad_number(void)
{
    register int r0 __asm__("r0") = 0;

    __asm__ volatile ("svc #200" : "+r" (r0) : : "r1", "r2", "r3", "r12", "memory");
    return r0;
}
_Static_assert(BAD_SYSCALL_NO == 200 && BAD_SYSCALL_NO >= SYSNO_COUNT, "svc_bad_number");

/* Kosul tutmazsa satiri kaydedip testten 0 (FAIL) ile cikar. */
#define CHECK(cond) \
    do { if (!(cond)) { fail_line = (uint32_t)__LINE__; return 0; } } while (0)

static int spawn(os_task_fn fn, void *arg, uint32_t prio, const char *name, int which)
{
    return os_task_create(fn, arg, prio, name,
                          which == 0 ? helper_stack_a : helper_stack_b, HELPER_STACK);
}

/* ---- yardimci gorevler ---- */
static void h_mutex(void *arg)
{
    (void)arg;
    (void)os_mutex_lock(&t_mutex);      /* ana test birakana kadar bekler */
    t_flag = 1;
    (void)os_mutex_unlock(&t_mutex);
}

static void h_sem(void *arg)
{
    (void)arg;
    if (os_sem_wait(&t_sem, OS_WAIT_FOREVER) == 0) {
        t_flag = 1;
    }
}

static void h_queue_recv(void *arg)
{
    uint32_t v = 0;

    (void)arg;
    if (os_queue_recv(&t_queue, &v, OS_WAIT_FOREVER) == 0) {
        t_value = v;
        t_flag = 1;
    }
}

static void h_queue_send(void *arg)
{
    (void)arg;
    if (os_queue_send(&t_queue, 99, OS_WAIT_FOREVER) == 0) {
        t_flag = 1;
    }
}

/* Baslangic anini bekler, sonra bitis anina kadar HIC uyumadan sayar. */
static void h_race(void *arg)
{
    uint32_t i = (uint32_t)arg;

    while (os_uptime_ms() < t_race_start) {
        os_sleep(1);
    }
    while (os_uptime_ms() < t_race_end) {
        t_race_count[i]++;
    }
}

/* AYRICALIKSIZ calisir (OS_TASK_USER ile olusturulur).
 * arg = 0: ayricalik bitini olcer, yukseltmeyi dener, svc kullanir.
 * arg = 1: kesmeleri kapatmayi dener (etkisiz kalmali), sonra uyur ve doner. */
static void h_user(void *arg)
{
    if ((uint32_t)arg == 0) {
        t_user[0] = read_control();
        __asm__ volatile ("msr control, %0" : : "r" (CONTROL_USE_PSP));  /* yok sayilmali */
        t_user[1] = read_control();
        t_user[2] = (uint32_t)sys_getpid();
        t_user[3] = read_control();     /* svc'den donuste ayricalik geri birakildi mi */
        (void)sys_sleep(5);             /* engelleyen cagri */
        t_user[4] = read_control();
        t_flag = 1;
        sys_exit();
    }
    __asm__ volatile ("cpsid i");       /* ayricaliksiz kipte etkisizdir */
    t_flag = 2;
    (void)sys_sleep(5);                 /* kesmeler gercekten kapansaydi sistem burada dururdu */
    t_flag = 3;
    /* fonksiyon doner: LR'deki sys_exit'e gidilir */
}

/* ---- testler: 1 = PASS, 0 = FAIL ---- */

/* 0: os_sleep istenen sure kadar uyutuyor mu */
static int test_sleep(void)
{
    uint32_t t0 = os_uptime_ms();
    uint32_t dt;

    os_sleep(50);
    dt = os_uptime_ms() - t0;
    CHECK(dt >= 49 && dt <= 55);
    return 1;
}

/* 1: mutex ikinci gorevi bekletiyor, birakilinca hemen ona geciyor mu */
static int test_mutex(void)
{
    os_mutex_t other = { 0 };
    int        id;

    CHECK(os_mutex_lock(&t_mutex) == 0);
    CHECK(os_mutex_trylock(&t_mutex) == -1);    /* zaten kilitli */
    t_flag = 0;
    id = spawn(h_mutex, 0, OS_PRIO_HIGH, "kt-mutex", 0);
    CHECK(id >= 0);
    CHECK(t_flag == 0);                         /* yardimci calisti ve takildi */
    CHECK(k_tasks[id].state == TASK_BLOCKED);
    os_sleep(10);
    CHECK(t_flag == 0);                         /* hala bekliyor */
    CHECK(os_mutex_unlock(&t_mutex) == 0);
    CHECK(t_flag == 1);                         /* oncelikli oldugu icin hemen calisti */
    CHECK(k_tasks[id].state == TASK_FREE);      /* ve bitti: yuva bosaldi */
    CHECK(t_mutex.owner == 0);
    CHECK(os_mutex_unlock(&other) == -1);       /* sahibi olmayan birakamaz */
    return 1;
}

/* 2: semafor sayaci, ust siniri, zaman asimi ve bekleyeni uyandirma */
static int test_sem(void)
{
    uint32_t t0;
    uint32_t dt;
    int      id;

    os_sem_init(&t_sem, 0, 2);
    t0 = os_uptime_ms();
    CHECK(os_sem_wait(&t_sem, 20) == -1);       /* kimse vermedi: zaman asimi */
    dt = os_uptime_ms() - t0;
    CHECK(dt >= 19 && dt <= 25);
    CHECK(os_sem_post(&t_sem) == 0);
    CHECK(os_sem_post(&t_sem) == 0);
    CHECK(os_sem_post(&t_sem) == -1);           /* ust sinir 2 */
    CHECK(os_sem_wait(&t_sem, OS_NO_WAIT) == 0);
    CHECK(os_sem_wait(&t_sem, OS_NO_WAIT) == 0);
    CHECK(os_sem_wait(&t_sem, OS_NO_WAIT) == -1);

    t_flag = 0;
    id = spawn(h_sem, 0, OS_PRIO_HIGH, "kt-sem", 0);
    CHECK(id >= 0);
    CHECK(t_flag == 0);
    CHECK(k_tasks[id].state == TASK_BLOCKED);
    CHECK(os_sem_post(&t_sem) == 0);
    CHECK(t_flag == 1);
    CHECK(t_sem.count == 0);
    return 1;
}

/* 3: kuyruk sirayi koruyor, dolu/bos durumlari, iki yonde bekletme */
static int test_queue(void)
{
    uint32_t v = 0;
    uint32_t t0;
    uint32_t dt;
    int      id;

    os_queue_init(&t_queue, t_qbuf, QUEUE_CAP_TEST);
    for (uint32_t i = 1; i <= QUEUE_CAP_TEST; i++) {
        CHECK(os_queue_send(&t_queue, i, OS_NO_WAIT) == 0);
    }
    CHECK(os_queue_send(&t_queue, 5, OS_NO_WAIT) == -1);        /* dolu */

    /* dolu kuyruga gonderen bekler; yer acilinca gonderir */
    t_flag = 0;
    id = spawn(h_queue_send, 0, OS_PRIO_HIGH, "kt-qsend", 0);
    CHECK(id >= 0);
    CHECK(t_flag == 0);
    CHECK(os_queue_recv(&t_queue, &v, OS_NO_WAIT) == 0);
    CHECK(v == 1);
    CHECK(t_flag == 1);                         /* yardimci 99'u ekledi */
    for (uint32_t i = 2; i <= QUEUE_CAP_TEST; i++) {
        CHECK(os_queue_recv(&t_queue, &v, OS_NO_WAIT) == 0);
        CHECK(v == i);                          /* giris sirasi korunuyor */
    }
    CHECK(os_queue_recv(&t_queue, &v, OS_NO_WAIT) == 0);
    CHECK(v == 99);
    CHECK(os_queue_recv(&t_queue, &v, OS_NO_WAIT) == -1);       /* bos */

    t0 = os_uptime_ms();
    CHECK(os_queue_recv(&t_queue, &v, 10) == -1);               /* zaman asimi */
    dt = os_uptime_ms() - t0;
    CHECK(dt >= 9 && dt <= 15);

    /* bos kuyruktan alan bekler; mesaj gelince alir */
    t_flag = 0;
    t_value = 0;
    id = spawn(h_queue_recv, 0, OS_PRIO_HIGH, "kt-qrecv", 0);
    CHECK(id >= 0);
    CHECK(t_flag == 0);
    CHECK(os_queue_send(&t_queue, 42, OS_NO_WAIT) == 0);
    CHECK(t_flag == 1);
    CHECK(t_value == 42);
    return 1;
}

/* 4: baglam degisimi R4-R11 ve S16-S31'i bozmuyor mu (kernel/ktest_regs.S) */
static int test_regs(void)
{
    uint32_t waited = 0;

    t_regs[0].seed = 0x11110000u;
    t_regs[1].seed = 0x22220000u;
    for (int i = 0; i < 2; i++) {
        t_regs[i].loops  = REGS_LOOPS;
        t_regs[i].done   = 0;
        t_regs[i].errors = 0;
    }
    CHECK(spawn(ktest_regs_worker, &t_regs[0], OS_PRIO_NORMAL, "kt-regs-a", 0) >= 0);
    CHECK(spawn(ktest_regs_worker, &t_regs[1], OS_PRIO_NORMAL, "kt-regs-b", 1) >= 0);
    while ((t_regs[0].done == 0 || t_regs[1].done == 0) && waited < REGS_TIMEOUT_MS) {
        os_sleep(10);
        waited += 10;
    }
    CHECK(t_regs[0].done == 1 && t_regs[1].done == 1);
    CHECK(t_regs[0].errors == 0);
    CHECK(t_regs[1].errors == 0);
    os_sleep(5);                                /* iki gorevin cikisini bekle */
    return 1;
}

/* 5: hic uyumayan iki esit oncelikli gorev islemciyi paylasiyor mu
 *
 * Iki yaris gorevi EN YUKSEK oncelikte calisir; yaris boyunca baska hicbir
 * gorev (bu test dahil) araya giremez. Yani birinden digerine gecisin tek yolu
 * zaman diliminin bitmesidir. Dilim calismasaydi ilk baslayan gorev sureyi tek
 * basina bitirir, digerinin sayaci 0 kalirdi. (Yaris surerken ekran ~0,1 sn durur.)
 */
static int test_slice(void)
{
    uint32_t a;
    uint32_t b;

    t_race_count[0] = 0;
    t_race_count[1] = 0;
    t_race_start = os_uptime_ms() + SLICE_START_MS;
    t_race_end   = t_race_start + SLICE_RACE_MS;
    CHECK(spawn(h_race, (void *)0, OS_PRIO_HIGH, "kt-yaris-a", 0) >= 0);
    CHECK(spawn(h_race, (void *)1, OS_PRIO_HIGH, "kt-yaris-b", 1) >= 0);
    os_sleep(SLICE_START_MS + SLICE_RACE_MS + 20);
    a = t_race_count[0];
    b = t_race_count[1];
    CHECK(a > 0 && b > 0);                      /* ikisi de calisti */
    CHECK(a < 2 * b && b < 2 * a);              /* yaklasik esit pay */
    os_sleep(5);                                /* iki gorevin cikisini bekle */
    return 1;
}

/* 6: scancode -> karakter cevirisi (drivers/kbd.S; klavye takili olmasa da calisir)
 *
 * Cevirici durum tuttugu icin (Shift, Ctrl, Caps Lock, onekler) kodlar SIRAYLA
 * verilir ve her birinin cikisi denetlenir. 0 = "bu kod karakter uretmez".
 */
static int test_kbd(void)
{
    static const struct { uint8_t code; uint8_t want; } seq[] = {
        /* 'a' bas, birak */
        { 0x1C, 'a' }, { 0xF0, 0 }, { 0x1C, 0 },
        /* sol Shift + a = 'A'; Shift birakilinca yine 'a' */
        { 0x12, 0 }, { 0x1C, 'A' }, { 0xF0, 0 }, { 0x1C, 0 }, { 0xF0, 0 }, { 0x12, 0 }, { 0x1C, 'a' },
        /* sag Shift + 1 = '!' ; iki Shift birden, biri birakilinca Shift hala gecerli */
        { 0x59, 0 }, { 0x16, '!' }, { 0x12, 0 }, { 0xF0, 0 }, { 0x59, 0 }, { 0x16, '!' },
        { 0xF0, 0 }, { 0x12, 0 }, { 0x16, '1' },
        /* Caps Lock ac: harf buyur, rakam degismez. Tus basili tutulunca klavye 58'i
         * tekrarlar; tekrar durumu cevirmemeli (2 basma kodu: tekrar sayilsaydi kapanirdi) */
        { 0x58, 0 }, { 0x58, 0 }, { 0xF0, 0 }, { 0x58, 0 },
        { 0x1C, 'A' }, { 0x16, '1' },
        /* Caps Lock + Shift = kucuk harf; Shift + rakam yine isaret */
        { 0x12, 0 }, { 0x1C, 'a' }, { 0x16, '!' }, { 0xF0, 0 }, { 0x12, 0 },
        /* Caps Lock kapat */
        { 0x58, 0 }, { 0xF0, 0 }, { 0x58, 0 }, { 0x1C, 'a' },
        /* Ctrl + c = 0x03; Ctrl birakilinca 'c'; sag Ctrl (E0 14) + s = 0x13 */
        { 0x14, 0 }, { 0x21, 0x03 }, { 0xF0, 0 }, { 0x14, 0 }, { 0x21, 'c' },
        { 0xE0, 0 }, { 0x14, 0 }, { 0x1B, 0x13 }, { 0xE0, 0 }, { 0xF0, 0 }, { 0x14, 0 }, { 0x1B, 's' },
        /* oklar ve digerleri (E0 onekli); birakma karakter uretmez */
        { 0xE0, 0 }, { 0x75, KEY_UP },   { 0xE0, 0 }, { 0xF0, 0 }, { 0x75, 0 },
        { 0xE0, 0 }, { 0x72, KEY_DOWN }, { 0xE0, 0 }, { 0x6B, KEY_LEFT }, { 0xE0, 0 }, { 0x74, KEY_RIGHT },
        { 0xE0, 0 }, { 0x6C, KEY_HOME }, { 0xE0, 0 }, { 0x69, KEY_END },  { 0xE0, 0 }, { 0x71, KEY_DELETE },
        /* ayni kodlar oneksiz: tus takimi rakamlari */
        { 0x75, '8' }, { 0x6C, '7' },
        /* E0 12 ("sahte Shift") Shift'i ACMAMALI */
        { 0xE0, 0 }, { 0x12, 0 }, { 0x1C, 'a' },
        /* Enter, Backspace, bosluk, Tab, Esc */
        { 0x5A, KEY_ENTER }, { 0x66, KEY_BACKSPACE }, { 0x29, ' ' }, { 0x0D, KEY_TAB }, { 0x76, KEY_ESC },
        /* Shift + isaretler */
        { 0x12, 0 }, { 0x4A, '?' }, { 0x4C, ':' }, { 0x54, '{' }, { 0x0E, '~' }, { 0xF0, 0 }, { 0x12, 0 },
        { 0x4A, '/' }, { 0x4C, ';' }, { 0x54, '[' }, { 0x0E, '`' },
        /* bilinmeyen ve tablo disi kodlar */
        { 0x00, 0 }, { 0x01, 0 }, { 0x83, 0 }, { 0xFF, 0 }, { 0xAA, 0 },
        /* her seyden sonra durum temiz mi */
        { 0x1C, 'a' },
    };

    kbd_reset_state();
    for (uint32_t i = 0; i < sizeof(seq) / sizeof(seq[0]); i++) {
        if (kbd_translate(seq[i].code) != seq[i].want) {
            fail_line = 10000u + i;     /* 10000 + dizideki sira: hangi adimda tutmadi */
            kbd_reset_state();
            return 0;
        }
    }
    kbd_reset_state();
    return 1;
}

/* 7: hata ayiklama girisi (kbd_inject). PC'nin yaptigini taklit eder: kutuya bayt
 * koyar, wr'yi artirir; klavye gorevinin KBD_POLL_MS icinde okumasini bekler.
 * 0 bayti gonderilir (surucu atlar) ki ekrandaki yazi alani kirlenmesin; karakterin
 * kuyruga girip ekrana ciktigi tools/termkey.py ile kartta denenir. Uc tur x 7 bayt:
 * sayac kutu boyunu (16) asar, sarma da sinanir. Son adim bozuk wr'nin atildigini dener. */
static int test_inject(void)
{
    for (uint32_t round = 0; round < 3; round++) {
        uint32_t wr = kbd_inject.wr;

        CHECK(kbd_inject.rd == wr);
        for (uint32_t i = 0; i < 7; i++) {
            kbd_inject.buf[(wr + i) & (KBD_INJ_LEN - 1)] = 0;
        }
        kbd_inject.wr = wr + 7;
        os_sleep(3 * KBD_POLL_MS);
        CHECK(kbd_inject.rd == wr + 7);
    }
    kbd_inject.wr = kbd_inject.rd + KBD_INJ_LEN + 1;    /* olamayacak kadar ileri */
    os_sleep(3 * KBD_POLL_MS);
    CHECK(kbd_inject.rd == kbd_inject.wr);
    return 1;
}

/* 8: sistem cagrisi yolu (svc -> SVC_Handler -> k_svc_enter -> tablo), ayricalikli
 * cagirandan. Donuste ayricalik korunmali. Ayrica isaretci denetimi. */
static int test_syscall(void)
{
    uint32_t t0;
    uint32_t dt;

    CHECK(sys_getpid() == (int)os_current_id());
    t0 = os_uptime_ms();
    CHECK(sys_uptime_ms() - t0 <= 1);
    CHECK(sys_sleep(20) == 0);                  /* svc icinden engellenme */
    dt = os_uptime_ms() - t0;
    CHECK(dt >= 19 && dt <= 26);
    CHECK(sys_yield() == 0);
    CHECK(svc_bad_number() == -E_NOSYS);
    CHECK((read_control() & CONTROL_NPRIV) == 0);       /* hala ayricalikli */

    CHECK(k_user_range_ok(MEM_RAM_BASE, 16, 1) == 1);
    CHECK(k_user_range_ok(MEM_RAM_BASE + MEM_RAM_SIZE - 16, 16, 1) == 1);   /* tam sonda biter */
    CHECK(k_user_range_ok(MEM_RAM_BASE + MEM_RAM_SIZE - 16, 17, 1) == 0);   /* 1 bayt tasar */
    CHECK(k_user_range_ok(MEM_RAM_BASE + MEM_RAM_SIZE, 1, 0) == 0);
    CHECK(k_user_range_ok(MEM_RAM_BASE - 1, 2, 0) == 0);
    CHECK(k_user_range_ok(MEM_CCM_BASE + 100, 100, 1) == 1);
    CHECK(k_user_range_ok(MEM_FLASH_BASE + 100, 100, 0) == 1);     /* flash okunur */
    CHECK(k_user_range_ok(MEM_FLASH_BASE + 100, 100, 1) == 0);     /* ama yazilmaz */
    CHECK(k_user_range_ok(0, 4, 0) == 0);
    CHECK(k_user_range_ok(0x40000000u, 4, 0) == 0);                /* cevre birimleri */
    CHECK(k_user_range_ok(MEM_RAM_BASE + 8, 0xFFFFFFFFu, 0) == 0); /* adres + boy tasmasi */
    return 1;
}

/* 9: ayricaliksiz gorev. Ayricalik biti 1 mi, kendini yukseltemiyor mu, svc'den
 * sonra yine ayricaliksiz mi, engelleyen cagri calisiyor mu, kesmeleri kapatamiyor mu. */
static int test_user(void)
{
    int id;

    t_flag = 0;
    for (uint32_t i = 0; i < 5; i++) {
        t_user[i] = 0;
    }
    id = spawn(h_user, (void *)0, OS_PRIO_NORMAL | OS_TASK_USER, "kt-kullanici", 0);
    CHECK(id >= 0);
    os_sleep(30);
    CHECK(t_flag == 1);
    CHECK((t_user[0] & CONTROL_NPRIV) != 0);    /* ayricaliksiz basladi */
    CHECK((t_user[1] & CONTROL_NPRIV) != 0);    /* CONTROL'e yazma yok sayildi */
    CHECK(t_user[2] == (uint32_t)id);           /* svc dogru sonucu dondurdu */
    CHECK((t_user[3] & CONTROL_NPRIV) != 0);    /* svc'den sonra yine ayricaliksiz */
    CHECK((t_user[4] & CONTROL_NPRIV) != 0);    /* uyuyup uyandiktan sonra da */
    CHECK(k_tasks[id].state == TASK_FREE);      /* sys_exit yuvayi bosaltti */
    CHECK((read_control() & CONTROL_NPRIV) == 0);       /* bu gorev etkilenmedi */

    /* Ancak yukaridakiler tuttuysa: kesme kapatma denemesi. (Yardimci yanlislikla
     * ayricalikli calissaydi cpsid sistemi dondururdu; once onu eledik.) */
    id = spawn(h_user, (void *)1, OS_PRIO_NORMAL | OS_TASK_USER, "kt-kullanici", 0);
    CHECK(id >= 0);
    os_sleep(30);
    CHECK(t_flag == 3);
    CHECK(k_tasks[id].state == TASK_FREE);      /* fonksiyon dondu -> sys_exit */
    return 1;
}

/* PC'nin (termkey.py) yaptigi gibi hata ayiklama kutusuna tus koyar. */
static void inject_keys(const uint8_t *keys, uint32_t n)
{
    uint32_t wr = kbd_inject.wr;

    for (uint32_t i = 0; i < n; i++) {
        kbd_inject.buf[(wr + i) & (KBD_INJ_LEN - 1)] = keys[i];
    }
    kbd_inject.wr = wr + n;
}

/* 10: konsol sistem cagrilari. Yazma: arguman denetimleri ve gercek bir satir.
 * Okuma: kutuya konan tuslar klavye gorevi -> kuyruk -> satir disiplini yolundan
 * gecip sys_read'den cikmali (yankisi ekranda gorunur). Sonra ham kip. */
static int test_tty(void)
{
    static const char    msg[] = "  (sys_write ile yazildi) ";
    static const uint8_t line_keys[] = { 'a', 'b', 'x', KEY_BACKSPACE, 'c', KEY_ENTER };
    static const uint8_t raw_keys[] = { KEY_UP, 'q' };
    char buf[16];

    CHECK(sys_write(1, msg, 0) == 0);
    CHECK(sys_write(3, msg, 1) == -E_BADF);
    CHECK(sys_write(-1, msg, 1) == -E_BADF);
    CHECK(sys_write(1, (const void *)0x40000000u, 4) == -E_FAULT);
    CHECK(sys_write(1, (const void *)(MEM_RAM_BASE + MEM_RAM_SIZE - 2), 4) == -E_FAULT);
    CHECK(sys_write(1, msg, sizeof msg - 1) == (int)(sizeof msg - 1));
    CHECK(sys_write(2, msg, 0) == 0);

    CHECK(sys_read(3, buf, 1) == -E_BADF);
    CHECK(sys_read(0, buf, 0) == 0);
    CHECK(sys_read(0, (void *)MEM_FLASH_BASE, 4) == -E_FAULT);     /* flash'a okunamaz */
    CHECK(sys_tty_mode(9) == -E_INVAL);

    CHECK(sys_tty_mode(TTY_MODE_CANON) == 0);
    inject_keys(line_keys, sizeof line_keys);
    CHECK(sys_read(0, buf, sizeof buf) == 4);                       /* "abc\n": x silindi */
    CHECK(buf[0] == 'a' && buf[1] == 'b' && buf[2] == 'c' && buf[3] == '\n');

    CHECK(sys_tty_mode(TTY_MODE_RAW) == 0);
    inject_keys(raw_keys, sizeof raw_keys);
    CHECK(sys_read(0, buf, sizeof buf) == 1 && (uint8_t)buf[0] == KEY_UP);     /* tek tus, aninda */
    CHECK(sys_read(0, buf, sizeof buf) == 1 && buf[0] == 'q');
    CHECK(sys_tty_mode(TTY_MODE_CANON) == 0);
    CHECK((read_control() & CONTROL_NPRIV) == 0);
    return 1;
}

/* 11: sabit bloklu ayirici. Butun bloklar alinabiliyor mu, ayri mi, havuz
 * dolunca 0 donuyor mu, hatali / cift birakma reddediliyor mu. */
static int test_kmem(void)
{
    static void *blk[KMEM_BLOCKS];
    uint32_t base = kmem_free_count();
    uint32_t n = 0;

    CHECK(base == KMEM_BLOCKS);                 /* testten once kimse blok tutmuyor */
    for (n = 0; n < KMEM_BLOCKS; n++) {
        blk[n] = kmem_alloc();
        CHECK(blk[n] != 0);
        CHECK(((uint32_t)blk[n] & 7u) == 0);
        if (n > 0) {                            /* bloklar ust uste binmez */
            CHECK((uint32_t)blk[n] - (uint32_t)blk[n - 1] == KMEM_BLOCK_SIZE);
        }
        ((uint8_t *)blk[n])[0] = (uint8_t)n;    /* iki ucuna yaz */
        ((uint8_t *)blk[n])[KMEM_BLOCK_SIZE - 1] = (uint8_t)~n;
    }
    CHECK(kmem_free_count() == 0);
    CHECK(kmem_alloc() == 0);                   /* havuz dolu */
    for (n = 0; n < KMEM_BLOCKS; n++) {
        CHECK(((uint8_t *)blk[n])[0] == (uint8_t)n);
        CHECK(((uint8_t *)blk[n])[KMEM_BLOCK_SIZE - 1] == (uint8_t)~n);
    }
    CHECK(kmem_free(blk[37]) == 0);
    CHECK(kmem_free_count() == 1);
    CHECK(kmem_free(blk[37]) == -1);            /* cift birakma */
    CHECK(kmem_free((uint8_t *)blk[5] + 4) == -1);      /* blok basi degil */
    CHECK(kmem_free(blk) == -1);                /* havuz disi (bu dizinin kendisi) */
    CHECK(kmem_free((void *)MEM_CCM_BASE) == -1);
    CHECK(kmem_free((uint8_t *)blk[KMEM_BLOCKS - 1] + KMEM_BLOCK_SIZE) == -1);  /* havuzun hemen sonrasi */
    CHECK(kmem_free((uint8_t *)blk[0] - KMEM_BLOCK_SIZE) == -1);                /* hemen oncesi */
    CHECK(kmem_free(0) == -1);
    CHECK(kmem_free_count() == 1);
    CHECK(kmem_alloc() == blk[37]);             /* bosalan blok geri gelir */
    CHECK(kmem_free(blk[0]) == 0);
    CHECK(kmem_free(blk[63]) == 0);
    CHECK(kmem_free(blk[32]) == 0);             /* ikinci harita sozcugunun ilk biti */
    CHECK(kmem_free_count() == 3);
    CHECK(kmem_alloc() == blk[0]);              /* en dusuk numarali bos blok */
    CHECK(kmem_alloc() == blk[32]);
    CHECK(kmem_alloc() == blk[63]);
    for (n = 0; n < KMEM_BLOCKS; n++) {
        CHECK(kmem_free(blk[n]) == 0);
    }
    CHECK(kmem_free_count() == KMEM_BLOCKS);
    return 1;
}

static int has_text(const char *buf, int len, const char *word)
{
    for (int i = 0; i < len; i++) {
        int k = 0;

        while (word[k] != '\0' && i + k < len && buf[i + k] == word[k]) {
            k++;
        }
        if (word[k] == '\0') {
            return 1;
        }
    }
    return 0;
}

/* 12: dosya sistemi cagrilari, gercek /dev ve /proc uzerinde (svc yolundan). */
static int test_vfs(void)
{
    static char buf[KMEM_BLOCK_SIZE];
    struct sys_stat st;
    struct sys_dirent ent;
    uint32_t led_before = led_get(LED_BLUE);
    uint32_t t0;
    uint32_t sec;
    int fd;
    int n;

    /* fd 0-2 acik baslar; ilk bos numara 3 */
    fd = sys_open("/proc/uptime", O_RDONLY);
    CHECK(fd == 3);
    t0 = os_uptime_ms();
    n = sys_read(fd, buf, sizeof buf);
    CHECK(n >= 6 && buf[n - 1] == '\n' && buf[n - 5] == '.');   /* "S.mmm\n" */
    sec = 0;
    for (int i = 0; i < n - 5; i++) {
        CHECK(buf[i] >= '0' && buf[i] <= '9');
        sec = sec * 10u + (uint32_t)(buf[i] - '0');
    }
    CHECK(sec == t0 / 1000u || sec == (t0 + 5u) / 1000u);
    CHECK(sys_read(fd, buf, sizeof buf) == 0);          /* konum ilerledi: dosya sonu */
    CHECK(sys_lseek(fd, 0, SEEK_SET) == 0);
    CHECK(sys_read(fd, buf, 1) == 1 && buf[0] >= '0' && buf[0] <= '9');
    CHECK(sys_write(fd, "1", 1) == -E_BADF);            /* okumak icin acildi */
    CHECK(sys_close(fd) == 0);
    CHECK(sys_close(fd) == -E_BADF);
    CHECK(sys_open("/proc/uptime", O_WRONLY) == -E_ROFS);       /* procfs salt okunur */

    /* /proc/tasks: bu gorevin ve klavye gorevinin adi gecmeli; kmem blogu geri verilmeli */
    fd = sys_open("/proc/tasks", O_RDONLY);
    CHECK(fd == 3);
    n = sys_read(fd, buf, sizeof buf);
    CHECK(n > 40 && has_text(buf, n, "klavye") && has_text(buf, n, "calisiyor"));
    CHECK(sys_close(fd) == 0);
    fd = sys_open("/proc/meminfo", O_RDONLY);
    n = sys_read(fd, buf, sizeof buf);
    CHECK(n > 40 && has_text(buf, n, "kmem bos"));
    CHECK(sys_close(fd) == 0);
    CHECK(kmem_free_count() == KMEM_BLOCKS);

    /* /dev/led_blue: yazinca gercek LED degisir, okuyunca durumu gelir */
    fd = sys_open("/dev/led_blue", O_RDWR);
    CHECK(fd == 3);
    CHECK(sys_write(fd, "on\n", 3) == 3 && led_get(LED_BLUE) == 1);
    CHECK(sys_read(fd, buf, sizeof buf) == 3 && buf[0] == 'o' && buf[1] == 'n' && buf[2] == '\n');
    CHECK(sys_write(fd, "off", 3) == 3 && led_get(LED_BLUE) == 0);
    CHECK(sys_read(fd, buf, sizeof buf) == 4 && buf[1] == 'f');     /* aygit: konum tutulmaz */
    CHECK(sys_write(fd, "1", 1) == 1 && led_get(LED_BLUE) == 1);
    CHECK(sys_write(fd, "belki", 5) == -E_INVAL && led_get(LED_BLUE) == 1);
    CHECK(sys_lseek(fd, 0, SEEK_SET) == -E_INVAL);
    CHECK(sys_write(fd, led_before ? "on" : "off", led_before ? 2 : 3) > 0);
    CHECK(sys_close(fd) == 0);

    /* /dev/null */
    fd = sys_open("/dev/null", O_RDWR);
    CHECK(sys_write(fd, buf, 100) == 100);
    CHECK(sys_read(fd, buf, 100) == 0);
    CHECK(sys_close(fd) == 0);

    /* hatalar ve isaretci denetimi */
    CHECK(sys_open("/dev/yok", O_RDONLY) == -E_NOENT);
    CHECK(sys_open("/yok/x", O_RDONLY) == -E_NOENT);
    CHECK(sys_open("/dev/null/x", O_RDONLY) == -E_NOTDIR);
    CHECK(sys_open("/dev", O_WRONLY) == -E_ISDIR);
    CHECK(sys_open((const char *)0x40000000u, O_RDONLY) == -E_FAULT);
    CHECK(sys_open((const char *)0, O_RDONLY) == -E_FAULT);
    CHECK(sys_stat("/dev", (struct sys_stat *)MEM_FLASH_BASE) == -E_FAULT);
    CHECK(sys_getcwd((char *)MEM_FLASH_BASE, 16) == -E_FAULT);
    CHECK(sys_stat("/dev/tty", &st) == 0 && st.type == FS_TYPE_DEV);
    CHECK(sys_stat("/proc", &st) == 0 && st.type == FS_TYPE_DIR);
    CHECK(sys_stat("/proc/tasks", &st) == 0 && st.type == FS_TYPE_FILE);

    /* calisma dizini ve goreli yol */
    CHECK(sys_getcwd(buf, sizeof buf) == 1 && buf[0] == '/' && buf[1] == '\0');
    CHECK(sys_chdir("/proc/tasks") == -E_NOTDIR);
    CHECK(sys_chdir("dev") == 0);
    CHECK(sys_getcwd(buf, sizeof buf) == 4 && buf[1] == 'd' && buf[4] == '\0');
    CHECK(sys_stat("null", &st) == 0 && st.type == FS_TYPE_DEV);
    CHECK(sys_stat("../proc/uptime", &st) == 0 && st.type == FS_TYPE_FILE);
    CHECK(sys_chdir("..") == 0);
    CHECK(sys_getcwd(buf, sizeof buf) == 1);

    /* klasor listeleme: kok TermFS'tir; dev ve proc onun bos klasorleri (mount noktalari) */
    fd = sys_open("/", O_RDONLY);
    CHECK(fd == 3);
    CHECK(sys_readdir(fd, &ent) == 1 && ent.name[0] == 'd' && ent.type == FS_TYPE_DIR);
    CHECK(sys_readdir(fd, &ent) == 1 && ent.name[0] == 'p');
    CHECK(sys_readdir(fd, &ent) == 1 && ent.name[0] == 'e');    /* etc, home: TermFS'ten */
    CHECK(sys_readdir(fd, &ent) == 1 && ent.name[0] == 'h');
    CHECK(sys_readdir(fd, &ent) == 0);
    CHECK(sys_read(fd, buf, 4) == -E_ISDIR);
    CHECK(sys_close(fd) == 0);

    /* fd tablosu: 3..7 dolar, sonra -E_MFILE; kapatinca yer acilir */
    for (fd = 3; fd < FS_FD_MAX; fd++) {
        CHECK(sys_open("/dev/null", O_RDONLY) == fd);
    }
    CHECK(sys_open("/dev/null", O_RDONLY) == -E_MFILE);
    for (fd = 3; fd < FS_FD_MAX; fd++) {
        CHECK(sys_close(fd) == 0);
    }
    CHECK((read_control() & CONTROL_NPRIV) == 0);
    return 1;
}

/* 13: TermFS, gercek goruntu (CCM RAM) uzerinde ve svc yolundan. Mantigin
 * ayrintili testi PC'dedir (tests/test_termfs.c); burada kartta da ayni
 * calistigi, kilidin ve isaretci denetiminin yerinde oldugu sinanir. */
static int test_termfs(void)
{
    static char buf[KMEM_BLOCK_SIZE];
    static char big[700];
    termfs_stats_t before;
    termfs_stats_t now;
    struct sys_stat st;
    int fd;
    int n;

    CHECK(fs_init_error == 0);
    CHECK(termfs_check() == 0);
    termfs_stats(&before);

    /* ilk acilis dosyalari */
    fd = sys_open("/etc/motd", O_RDONLY);
    CHECK(fd == 3);
    n = sys_read(fd, buf, sizeof buf);
    CHECK(n > 10 && has_text(buf, n, "TermOS"));
    CHECK(sys_close(fd) == 0);
    CHECK(sys_stat("/home/readme.txt", &st) == 0 && st.type == FS_TYPE_FILE && st.size > 10);

    /* klasor + dosya: blok sinirini asan yazma, geri okuma */
    CHECK(sys_mkdir("/kt") == 0);
    CHECK(sys_mkdir("/kt") == -E_EXIST);
    CHECK(sys_chdir("/kt") == 0);
    for (uint32_t i = 0; i < sizeof big; i++) {
        big[i] = (char)('a' + i % 23u);
    }
    fd = sys_open("a.bin", O_RDWR | O_CREAT);
    CHECK(fd == 3);
    CHECK(sys_write(fd, big, sizeof big) == (int)sizeof big);
    CHECK(sys_lseek(fd, 500, SEEK_SET) == 500);
    CHECK(sys_read(fd, buf, 100) == 100);
    for (uint32_t i = 0; i < 100; i++) {
        CHECK(buf[i] == big[500 + i]);
    }
    CHECK(sys_read(fd, buf, sizeof buf) == 100 && sys_read(fd, buf, 1) == 0);
    CHECK(sys_stat("/kt/a.bin", &st) == 0 && st.size == sizeof big);
    termfs_stats(&now);
    CHECK(now.blocks_free == before.blocks_free - 3);          /* klasor 1 + dosya 2 blok */
    CHECK(now.inodes_free == before.inodes_free - 2);

    /* acik dosya silinmez; ekleme; tasima; bos olmayan klasor silinmez */
    CHECK(sys_unlink("a.bin") == -E_BUSY);
    CHECK(sys_close(fd) == 0);
    fd = sys_open("a.bin", O_WRONLY | O_APPEND);
    CHECK(sys_write(fd, "SON", 3) == 3);
    CHECK(sys_close(fd) == 0);
    CHECK(sys_stat("a.bin", &st) == 0 && st.size == sizeof big + 3);
    CHECK(sys_rename("a.bin", "/home/b.bin") == 0);
    CHECK(sys_stat("a.bin", &st) == -E_NOENT);
    CHECK(sys_rename("/home/b.bin", "/dev/b.bin") == -E_XDEV);
    CHECK(sys_rename("/home/b.bin", "/kt/c.bin") == 0);
    CHECK(sys_chdir("/") == 0);
    CHECK(sys_unlink("/kt") == -E_NOTEMPTY);
    CHECK(sys_unlink("/dev") == -E_BUSY);                       /* mount noktasi */
    CHECK(sys_mkdir("/proc/x") == -E_ROFS);
    CHECK(sys_open("/dev/yeni", O_WRONLY | O_CREAT) == -E_ROFS);

    /* isaretci denetimi */
    CHECK(sys_mkdir((const char *)0x40000000u) == -E_FAULT);
    CHECK(sys_unlink((const char *)0) == -E_FAULT);
    CHECK(sys_rename("/kt/c.bin", (const char *)0x40000000u) == -E_FAULT);
    CHECK(sys_stat("/kt/c.bin", &st) == 0);                     /* basarisiz tasima dosyayi oynatmadi */

    /* temizlik: disk basladigi duruma doner, goruntu tutarli */
    fd = sys_open("/kt/c.bin", O_RDONLY);
    CHECK(sys_lseek(fd, -3, SEEK_END) == (int)sizeof big);
    CHECK(sys_read(fd, buf, 8) == 3 && buf[0] == 'S' && buf[2] == 'N');
    CHECK(sys_close(fd) == 0);
    CHECK(sys_unlink("/kt/c.bin") == 0);
    CHECK(sys_unlink("/kt") == 0);
    termfs_stats(&now);
    CHECK(now.blocks_free == before.blocks_free && now.inodes_free == before.inodes_free);
    CHECK(termfs_check() == 0);
    CHECK((read_control() & CONTROL_NPRIV) == 0);
    return 1;
}

/* 14: flash surucusunun korumalari ve kalici kaydin durumu. Flash'a YAZMAZ ve
 * silmez (her acilista calistigi icin sektoru yipratirdi); yalnizca surucunun
 * izin verilmeyen sektor ve adresleri hicbir seye dokunmadan reddettigini
 * sinar. Gercek kayit "sync" komutuyla ve reset atilarak denenir. */
static int test_flash(void)
{
    static const uint32_t word[2] = { 0x12345678u, 0x9ABCDEF0u };
    const uint32_t first_code = *(const uint32_t *)MEM_FLASH_BASE;      /* vektor tablosunun basi */
    persist_stats_t ps;
    uint32_t c0;

    CHECK(flash_erase_sector(0) == -1);                 /* program kodu */
    CHECK(flash_erase_sector(9) == -1);
    CHECK(flash_erase_sector(12) == -1);
    CHECK(flash_erase_sector(0xFFFFFFFFu) == -1);
    CHECK(flash_write(MEM_FLASH_BASE, word, 1) == -1);
    CHECK(flash_write(FLASH_FS_ADDR_A - 4, word, 1) == -1);             /* alanin hemen oncesi */
    CHECK(flash_write(FLASH_FS_ADDR_A - 4, word, 2) == -1);
    CHECK(flash_write(FLASH_FS_ADDR_B + FLASH_FS_SECTOR_SIZE, word, 1) == -1);  /* hemen sonrasi */
    CHECK(flash_write(FLASH_FS_ADDR_B + FLASH_FS_SECTOR_SIZE - 4, word, 2) == -1);      /* sona tasar */
    CHECK(flash_write(FLASH_FS_ADDR_A + 2, word, 1) == -1);             /* hizasiz hedef */
    CHECK(flash_write(FLASH_FS_ADDR_A, (const uint8_t *)word + 1, 1) == -1);    /* hizasiz kaynak */
    CHECK(flash_write(FLASH_FS_ADDR_A, word, 0x40000000u) == -1);       /* sayi tasmasi */
    CHECK(flash_write(MEM_RAM_BASE, word, 1) == -1);
    CHECK(*(const uint32_t *)MEM_FLASH_BASE == first_code);             /* kod yerinde */

    c0 = cyc_read();                                    /* cevrim sayaci ilerliyor */
    os_sleep(10);
    c0 = cyc_read() - c0;
    CHECK(c0 > 1000u);

    persist_get(&ps);
    CHECK(ps.errors == 0);
    CHECK(ps.loaded ? (ps.slot == 0 || ps.slot == 1) && ps.seq > 0 : 1);
    return 1;
}

/* 16: sys_poll (sureli tus bekleme) ve gorev basina CPU sayaci (top bunlari kullanir).
 * Panik ekrani ve reboot burada SINANMAZ: ikisi de sistemi durdurur. */
static int test_poll_cpu(void)
{
    uint32_t me = os_current_id();
    uint32_t t0;
    uint32_t dt;
    uint32_t idle0;
    uint32_t mine0;
    int fd;

    CHECK(sys_poll(7, 0) == -E_BADF);
    CHECK(sys_poll(-1, 0) == -E_BADF);
    fd = sys_open("/dev/null", O_RDONLY);
    CHECK(fd >= 0);
    CHECK(sys_poll(fd, 1000) == 1);             /* tty disindakiler bekletmez */
    CHECK(sys_close(fd) == 0);

    t0 = os_uptime_ms();
    CHECK(sys_poll(0, 0) == 0);                 /* tus yok, bekleme yok */
    CHECK(os_uptime_ms() - t0 <= 1);
    CHECK(sys_poll(0, 30) == 0);                /* tus yok: 30 ms sonra doner */
    dt = os_uptime_ms() - t0;
    CHECK(dt >= 29 && dt <= 36);

    idle0 = k_task_ticks[0];                    /* 0 numarali gorev: idle */
    mine0 = k_task_ticks[me];
    os_sleep(50);                               /* uyurken zaman idle'a yazilir */
    CHECK(k_task_ticks[0] - idle0 >= 40 && k_task_ticks[0] - idle0 <= 51);
    CHECK(k_task_ticks[me] - mine0 <= 2);
    t0 = os_uptime_ms();
    while (os_uptime_ms() - t0 < 30) {          /* mesgul beklerken bu goreve yazilir */
    }
    CHECK(k_task_ticks[me] - mine0 >= 25 && k_task_ticks[me] - mine0 <= 34);
    return 1;
}

/* 17: /dev/gfx ve FPGA'nin grafik katmani. SWAP gonderilince FPGA "SWAP bekliyor"
 * demeli ve en gec bir kare (16,7 ms) sonra gerceklestirmeli. Bu, FPGA'da Asama 14
 * tasariminin yuklu oldugunu ve komut FIFO'su + rasterizer + vsync yolunun
 * calistigini gosterir (eski tasarim bu komutlari tanimaz: durum hep 0 gelir).
 * Ekran metin modunda kalir; cizilen tek sey gorunmeyen tampona siyah GFX_CLEAR.
 * Aygit acik kalmasin diye denetimler dosya kapandiktan SONRA yapilir. */
static int test_gfx(void)
{
    static const uint8_t frame[] = { GPU_OP_GFX_CLEAR, COL_BLACK, GPU_OP_SWAP };
    static const uint8_t bad[] = { GPU_OP_CLEAR, 0x07 };
    uint8_t  st = 0xFF;
    uint32_t t0;
    uint32_t worst = 0;
    int r_busy, r_bad, r_idle, r_close;
    int r_write = 0, r_read = 0;
    int seen = 0;
    int fd = sys_open("/dev/gfx", O_RDWR);

    CHECK(fd >= 0);
    r_busy = sys_open("/dev/gfx", O_RDWR);
    r_bad = sys_write(fd, bad, sizeof bad);
    r_idle = sys_read(fd, &st, 1);
    for (uint32_t i = 0; i < 3 && !seen; i++) {         /* SWAP tam vsync'e denk gelirse yeniden dene */
        r_write = sys_write(fd, frame, sizeof frame);
        /* Rasterizer once GFX_CLEAR'i cizer (0,4 ms), SWAP'a ondan sonra gelir:
         * "SWAP bekliyor" biti gorunene ya da her sey bitene kadar sorgula. */
        for (uint32_t k = 0; k < GFX_TEST_POLLS; k++) {
            uint8_t now = gfx_status();

            if ((now & GFX_ST_SWAP) != 0) {
                seen = 1;
                break;
            }
            if (now == 0) {
                break;
            }
        }
        t0 = os_uptime_ms();
        r_read = sys_read(fd, &st, 1);
        if (os_uptime_ms() - t0 > worst) {
            worst = os_uptime_ms() - t0;
        }
    }
    r_close = sys_close(fd);
    CHECK(r_busy == -E_BUSY);
    CHECK(r_bad == -E_INVAL);
    CHECK(r_idle == 1);
    CHECK(r_write == (int)sizeof frame);
    CHECK(seen);                                /* FPGA "SWAP bekliyor" dedi */
    CHECK(r_read == 1 && st == 0);              /* ... ve gerceklestirdi */
    CHECK(worst <= 20);                         /* en gec bir kare sonra */
    CHECK(r_close == 0);
    return 1;
}

static const struct {
    const char *name;
    int       (*fn)(void);
} tests[KTEST_COUNT] = {
    { "uyku (os_sleep)",    test_sleep },
    { "mutex",              test_mutex },
    { "semafor",            test_sem   },
    { "mesaj kuyrugu",      test_queue },
    { "baglam (yazmaclar)", test_regs  },
    { "zaman dilimi",       test_slice },
    { "klavye cevirisi",    test_kbd   },
    { "PC'den tus kutusu",  test_inject },
    { "sistem cagrisi",     test_syscall },
    { "ayricaliksiz gorev", test_user  },
    { "konsol (tty)",       test_tty   },
    { "bellek ayirici",     test_kmem  },
    { "dosya sistemi (VFS)", test_vfs  },
    { "TermFS",             test_termfs },
    { "flash korumalari",   test_flash },
    { "sureli bekleme, CPU", test_poll_cpu },
    { "grafik (/dev/gfx)",  test_gfx },
};

/* Adi yazar ve KT_NAME_WIDTH sutuna kadar noktayla doldurur. */
static void print_name(const char *name)
{
    char     field[KT_NAME_WIDTH + 3];
    uint32_t i = 0;

    field[i++] = ' ';
    field[i++] = ' ';
    while (*name != '\0' && i < KT_NAME_WIDTH) {
        field[i++] = *name++;
    }
    field[i++] = ' ';
    while (i < KT_NAME_WIDTH + 2) {
        field[i++] = '.';
    }
    field[i++] = ' ';
    (void)tty_write(field, i);
}

void ktest_task(void *arg)
{
    char     num[12];
    uint32_t passed = 0;

    (void)arg;
    tty_puts("ktest (cekirdek oz-testi):\n");
    for (uint32_t i = 0; i < KTEST_COUNT; i++) {
        print_name(tests[i].name);
        fail_line = 0;
        if (tests[i].fn()) {
            ktest_result[i] = KTEST_PASS;
            passed++;
            tty_puts(TXT_PASS);
        } else {
            ktest_result[i] = KTEST_FAIL;
            ktest_fail_line[i] = fail_line;
            tty_puts(TXT_FAIL);
            (void)fmt_u32(fail_line, num);
            tty_puts(num);
            tty_puts("\n");
        }
    }

    tty_puts(passed == KTEST_COUNT ? ESC "[32m" : ESC "[41;37m");
    tty_puts("Sonuc: ");
    (void)fmt_u32(passed, num);
    tty_puts(num);
    tty_puts(" / ");
    (void)fmt_u32(KTEST_COUNT, num);
    tty_puts(num);
    tty_puts(" PASS" ESC "[0m\n");
    ktest_done = 1;
}
