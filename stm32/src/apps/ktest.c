/*
 * ktest.c — cekirdek oz-testi (Asama 5 surumu)
 *
 * Cekirdek assembly ile yazildigi icin PC'de sinanamaz; bu testler kartta,
 * gercek zamanlayiciyla calisir. Her test PASS / FAIL olarak ekrana yazilir;
 * sonuclar ayrica ktest_result[] dizisinde durur (hata ayiklayiciyla okunabilir).
 * FAIL durumunda ktest_fail_line[], tutmayan kontrolun bu dosyadaki satir
 * numarasini verir (klavye testinde: 10000 + tutmayan adimin sirasi).
 *
 * Testlerin mantigi C'dedir ve cekirdegin assembly fonksiyonlarini disaridan
 * (bir uygulama gibi) cagirir. Yazmac butunlugu testi assembly gerektirdigi
 * icin kernel/ktest_regs.S'dedir.
 *
 * Simdilik acilista bir gorev olarak bir kez calisir; shell geldiginde
 * (Asama 11) "ktest" komutu olacak.
 */
#include <stdint.h>
#include "drivers.h"
#include "fmt.h"
#include "kernel.h"
#include "syscall.h"

#define KT_X            44      /* sonuclarin yazildigi sutun */
#define KT_ROW          4       /* ilk sonuc satiri */
#define KT_NAME_WIDTH   20
#define HELPER_STACK    1024
#define QUEUE_CAP_TEST  4
#define REGS_LOOPS      20000u
#define REGS_TIMEOUT_MS 3000u
#define SLICE_START_MS  10u     /* yaris gorevleri bu kadar sonra baslar */
#define SLICE_RACE_MS   100u    /* ve bu kadar sure yarisir */

#define ATTR_NAME   GPU_ATTR(COL_WHITE, COL_BLACK)
#define ATTR_PASS   GPU_ATTR(COL_GREEN, COL_BLACK)
#define ATTR_FAIL   GPU_ATTR(COL_WHITE, COL_RED)
#define ATTR_RUN    GPU_ATTR(COL_YELLOW, COL_BLACK)

volatile uint8_t  ktest_result[KTEST_COUNT];
volatile uint32_t ktest_fail_line[KTEST_COUNT];
volatile uint32_t ktest_done;
volatile uint32_t busy_count[2];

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
_Static_assert(BAD_SYSCALL_NO == 200 && BAD_SYSCALL_NO >= SYS_COUNT, "svc_bad_number");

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

static void busy_task(void *arg)
{
    uint32_t i = (uint32_t)arg;

    for (;;) {
        busy_count[i]++;                /* hic uyumaz: zaman dilimiyle bolunmeli */
    }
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

    /* Demo icin: hic uyumayan iki dusuk oncelikli gorev birak (ekranda sayaclari gorunur). */
    busy_count[0] = 0;
    busy_count[1] = 0;
    CHECK(spawn(busy_task, (void *)0, OS_PRIO_LOW, "mesgul-a", 0) >= 0);
    CHECK(spawn(busy_task, (void *)1, OS_PRIO_LOW, "mesgul-b", 1) >= 0);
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
    CHECK(sys_open("x", 0) == -E_NOSYS);        /* tabloda var, henuz yazilmadi */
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
};

void ktest_task(void *arg)
{
    char     num[12];
    uint32_t passed = 0;

    (void)arg;
    for (uint32_t i = 0; i < KTEST_COUNT; i++) {
        uint8_t row = (uint8_t)(KT_ROW + i);

        gpu_puts(KT_X, row, ATTR_NAME, tests[i].name);
        gpu_puts(KT_X + KT_NAME_WIDTH, row, ATTR_RUN, "...");
        fail_line = 0;
        if (tests[i].fn()) {
            ktest_result[i] = KTEST_PASS;
            passed++;
            gpu_puts(KT_X + KT_NAME_WIDTH, row, ATTR_PASS, "PASS");
        } else {
            ktest_result[i] = KTEST_FAIL;
            ktest_fail_line[i] = fail_line;
            gpu_puts(KT_X + KT_NAME_WIDTH, row, ATTR_FAIL, "FAIL");
            gpu_puts(KT_X + KT_NAME_WIDTH + 5, row, ATTR_NAME, "satir");
            (void)fmt_u32(fail_line, num);
            gpu_puts(KT_X + KT_NAME_WIDTH + 11, row, ATTR_NAME, num);
        }
    }

    gpu_puts(KT_X, KT_ROW + KTEST_COUNT + 1,
             passed == KTEST_COUNT ? ATTR_PASS : ATTR_FAIL, "Sonuc:   /   PASS");
    (void)fmt_u32(passed, num);
    gpu_puts(KT_X + 7, KT_ROW + KTEST_COUNT + 1,
             passed == KTEST_COUNT ? ATTR_PASS : ATTR_FAIL, num);
    (void)fmt_u32(KTEST_COUNT, num);
    gpu_puts(KT_X + 11, KT_ROW + KTEST_COUNT + 1,
             passed == KTEST_COUNT ? ATTR_PASS : ATTR_FAIL, num);
    ktest_done = 1;
    /* fonksiyon doner: gorev biter, yuvasi bosalir */
}
