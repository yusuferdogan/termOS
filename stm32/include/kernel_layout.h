/*
 * kernel_layout.h — C ve assembly arasinda PAYLASILAN sabitler
 *
 * Hem .c hem .S dosyalari include eder; bu yuzden burada yalnizca #define
 * bulunur (C bildirimi yok). Bir sabit iki tarafta da kullaniliyorsa tek
 * tanimi buradadir.
 *
 * Asama 4: LED numaralari, SPI hiz kodlari, GPU komutlari ve renkler.
 * Sonraki asamalarda TCB ofsetleri, syscall numaralari, hata kodlari eklenecek.
 */
#ifndef KERNEL_LAYOUT_H
#define KERNEL_LAYOUT_H

/* ---- Kart ustu LED'ler (GPIOD pin 12 + numara) ---- */
#define LED_GREEN           0       /* PD12 */
#define LED_ORANGE          1       /* PD13 */
#define LED_RED             2       /* PD14 */
#define LED_BLUE            3       /* PD15 */
#define LED_FIRST_PIN       12

/* ---- SPI2 hiz kodu: SCK = APB1 (42 MHz) / 2^(kod + 1) ---- */
#define SPI_BR_DIV8         2       /* 5,25 MHz (FPGA siniri ~6 MHz) */
#define SPI_BR_DIV64        5       /* 656 kHz (ilk test) */

/* ---- GPU pinleri (GPIOB) ---- */
#define GPU_PIN_KEY_IRQ     11      /* giris  <- FPGA PIN_53 */
#define GPU_PIN_NSS         12      /* cikis  -> FPGA PIN_43 */
#define GPU_PIN_SCK         13      /* SPI2   -> FPGA PIN_50 */
#define GPU_PIN_MISO        14      /* SPI2   <- FPGA PIN_51 */
#define GPU_PIN_MOSI        15      /* SPI2   -> FPGA PIN_46 */
#define GPU_SPI_AF          5       /* PB13/14/15 icin SPI2 = AF5 */

/* ---- GPU komutlari (CLAUDE.md bolum 3) ---- */
#define GPU_OP_NOP          0x00
#define GPU_OP_PUTC_AT      0x01
#define GPU_OP_WRITE        0x02
#define GPU_OP_CLEAR        0x03
#define GPU_OP_SCROLL       0x04
#define GPU_OP_CURSOR       0x05
#define GPU_OP_FILL_RECT    0x06
#define GPU_OP_STATUS       0x07
#define GPU_OP_GFX_MODE     0x10    /* mode */
#define GPU_OP_GFX_CLEAR    0x11    /* color */
#define GPU_OP_LINE         0x12    /* x0 y0 x1 y1 color */
#define GPU_OP_TRI          0x13    /* x0 y0 x1 y1 x2 y2 color */
#define GPU_OP_SWAP         0x14
#define GPU_OP_GFX_STATUS   0x15    /* cevap bir sonraki baytta: GFX_ST_* */

#define GPU_STATUS_IDLE     0x54    /* bosta: mesgul biti 0 + kimlik 0x54 */
#define GPU_STATUS_BUSY     0x80    /* bit 7: doldurma suruyor */
#define GPU_STATUS_ID_MASK  0x7F
#define GPU_READY_TRIES     1000    /* gpu_wait_ready en fazla bu kadar sorar */

#define GPU_COLS            80
#define GPU_ROWS            30

/* ---- Grafik katmani (Asama 14) ---- */
#define GFX_W               160
#define GFX_H               120
#define GFX_MODE_TEXT       0       /* yalnizca metin */
#define GFX_MODE_GFX        1       /* yalnizca grafik */
#define GFX_MODE_OVERLAY    2       /* grafik + ustunde bosluk olmayan metin hucreleri */
#define GFX_ST_HALF         0x01    /* komut FIFO'su yaridan fazla dolu */
#define GFX_ST_SWAP         0x02    /* SWAP vsync'i bekliyor */
#define GFX_ST_BUSY         0x04    /* rasterizer calisiyor ya da FIFO'da komut var */

#define GPU_CURSOR_HIDDEN   0
#define GPU_CURSOR_STEADY   1
#define GPU_CURSOR_BLINK    2

/* ---- Renkler: attr = (arka plan << 4) | yazi; bit 2 = R, bit 1 = G, bit 0 = B ---- */
#define COL_BLACK           0
#define COL_BLUE            1
#define COL_GREEN           2
#define COL_CYAN            3
#define COL_RED             4
#define COL_MAGENTA         5
#define COL_YELLOW          6
#define COL_WHITE           7
#define GPU_ATTR(fg, bg)    (((bg) << 4) | (fg))

/* ---- gpio_config() ayar sozcugu ---- */
#define GPIO_CFG_MODE_IN    0x000   /* bit [1:0] mod */
#define GPIO_CFG_MODE_OUT   0x001
#define GPIO_CFG_MODE_AF    0x002
#define GPIO_CFG_OPENDRAIN  0x004   /* bit [2]   cikis tipi */
#define GPIO_CFG_SPEED_LOW  0x000   /* bit [4:3] hiz */
#define GPIO_CFG_SPEED_MED  0x008
#define GPIO_CFG_SPEED_HIGH 0x010
#define GPIO_CFG_PULLUP     0x020   /* bit [6:5] cekme direnci */
#define GPIO_CFG_PULLDOWN   0x040
#define GPIO_CFG_AF(n)      ((n) << 7)  /* bit [10:7] alternatif fonksiyon */

/* ======================================================================== */
/* Cekirdek (Asama 5)                                                       */
/* ======================================================================== */

#define OS_MAX_TASKS        8       /* 2'nin kuvveti olmali (zamanlayici & 7 kullanir) */
#define OS_SLICE_TICKS      10      /* ayni oncelikte zaman dilimi (ms) */
#define OS_IDLE_STACK_BYTES 512

/* Oncelik: buyuk sayi = yuksek oncelik. 0 yalnizca bosta gorevi icindir. */
#define OS_PRIO_IDLE        0
#define OS_PRIO_LOW         1
#define OS_PRIO_NORMAL      2
#define OS_PRIO_HIGH        3

/* Gorev durumlari */
#define TASK_FREE           0       /* yuva bos */
#define TASK_READY          1       /* calisabilir (calisan gorev de READY'dir) */
#define TASK_SLEEPING       2       /* os_sleep: TCB_WAKE tick sonra uyanir */
#define TASK_BLOCKED        3       /* bir nesneyi (TCB_WAIT) bekliyor */
#define TASK_FAULT          4       /* yigin tasmasi goruldu, durduruldu */

/* TCB (gorev kontrol blogu) alan ofsetleri; C karsiligi kernel.h'de os_tcb_t */
#define TCB_SP              0       /* u32 kayitli yigin isaretcisi (PSP) */
#define TCB_STATE           4       /* u8  TASK_* */
#define TCB_PRIO            5       /* u8  OS_PRIO_* */
#define TCB_ID              6       /* u8  yuva numarasi */
#define TCB_SLICE           7       /* u8  kalan zaman dilimi (tick) */
#define TCB_WAKE            8       /* u32 kalan uyku / zaman asimi (tick); 0 = suresiz */
#define TCB_WAIT            12      /* u32 beklenen nesnenin adresi (0 = yok) */
#define TCB_MSG             16      /* u32 uyanma nedeni: 0 nesne, 1 zaman asimi */
#define TCB_STACK_LO        20      /* u32 yiginin en dusuk adresi (kanarya burada) */
#define TCB_STACK_SIZE      24      /* u32 yigin boyutu (bayt) */
#define TCB_NAME            28      /* u32 ad (const char *) */
#define TCB_SIZE            32

#define STACK_CANARY        0xDEADC0DE  /* yiginin en altindaki sozcuk */
#define STACK_FILL          0xA5A5A5A5  /* kullanilmamis yigin deseni */

/* Bekleme suresi argumanlari */
#define OS_NO_WAIT          0
#define OS_WAIT_FOREVER     0xFFFFFFFF

/* Semafor ve kuyruk alan ofsetleri (os_sem_t, os_queue_t) */
#define SEM_COUNT           0
#define SEM_MAX             4
#define QUEUE_BUF           0
#define QUEUE_CAP           4       /* gonderenler bu alanin ADRESINDE bekler */
#define QUEUE_HEAD          8
#define QUEUE_COUNT         12

/* ======================================================================== */
/* Klavye (Asama 6)                                                         */
/* ======================================================================== */

/* Ozel tuslar tek bayta eslenir (0x80 ve ustu; ASCII ile cakismaz). */
#define KEY_UP              0x80
#define KEY_DOWN            0x81
#define KEY_LEFT            0x82
#define KEY_RIGHT           0x83
#define KEY_HOME            0x84
#define KEY_END             0x85
#define KEY_DELETE          0x86
#define KEY_PGUP            0x87
#define KEY_PGDN            0x88
#define KEY_BACKSPACE       0x08
#define KEY_TAB             0x09
#define KEY_ENTER           0x0A
#define KEY_ESC             0x1B
/* Ctrl + harf = harfin alt 5 biti (Ctrl+C = 0x03, Ctrl+S = 0x13, Ctrl+Q = 0x11) */

#define KBD_QUEUE_LEN       32      /* cevrilmis karakter kuyrugu */
#define KBD_RAW_LOG         8       /* son ham scancode'lar (2'nin kuvveti) */
#define KBD_POLL_MS         20      /* kesme kacarsa KEY_IRQ pinine ve hata ayiklama kutusuna bu aralikla bakilir */
#define KBD_DRAIN_MAX       32      /* bir uyanista en fazla okunan bayt */
#define KBD_IRQ_PRIO        0x80    /* EXTI onceligi: SysTick/PendSV'den yuksek */

/* Hata ayiklama girisi: PC, ST-LINK uzerinden bu kutuya karakter yazar
 * (tools/termkey.py). Yazan yalnizca WR'yi ve BUF'i, kart yalnizca RD'yi degistirir. */
#define KBD_INJ_LEN         16      /* kutu boyu (2'nin kuvveti) */
#define KBD_INJ_WR          0       /* PC'nin yazdigi toplam bayt sayisi */
#define KBD_INJ_RD          4       /* kartin okudugu toplam bayt sayisi */
#define KBD_INJ_BUF         8       /* KBD_INJ_LEN bayt; indeks = sayac mod KBD_INJ_LEN */
#define KBD_INJ_SIZE        (KBD_INJ_BUF + KBD_INJ_LEN)

/* ======================================================================== */
/* Sistem cagrilari ve ayricalik (Asama 7)                                  */
/* ======================================================================== */

/* os_task_create'in oncelik argumanina VEYA'lanir: gorev ayricaliksiz baslar
 * ve cekirdege yalnizca svc ile girer. */
#define OS_TASK_USER_BIT    8
#define OS_TASK_USER        (1 << OS_TASK_USER_BIT)

/* Sistem cagrisi numaralari (CLAUDE.md 2.3.1; degisirse orada da guncelle) */
#define SYSNO_EXIT            0
#define SYSNO_SLEEP           1
#define SYSNO_YIELD           2
#define SYSNO_GETPID          3
#define SYSNO_OPEN            4
#define SYSNO_CLOSE           5
#define SYSNO_READ            6
#define SYSNO_WRITE           7
#define SYSNO_LSEEK           8
#define SYSNO_MKDIR           9
#define SYSNO_UNLINK          10
#define SYSNO_RENAME          11
#define SYSNO_STAT            12
#define SYSNO_READDIR         13
#define SYSNO_CHDIR           14
#define SYSNO_GETCWD          15
#define SYSNO_SYNC            16
#define SYSNO_TTY_MODE        17
#define SYSNO_UPTIME_MS       18
#define SYSNO_REBOOT          19
#define SYSNO_PANIC           20
#define SYSNO_POLL            21
#define SYSNO_COUNT           22

/* Hata kodlari: sistem cagrilari basarisizlikta bunlarin EKSILISINI dondurur
 * (sayilar Linux'takilerle ayni). */
#define E_NOENT             2       /* boyle bir dosya ya da klasor yok */
#define E_IO                5       /* aygit hatasi (flash yazilamadi / dogrulanamadi) */
#define E_BADF              9       /* gecersiz dosya tanimlayicisi */
#define E_NOMEM             12      /* bellek kalmadi */
#define E_ACCES             13      /* bu islem bu dosyada yapilamaz */
#define E_FAULT             14      /* gecersiz adres */
#define E_BUSY              16      /* kullanimda (acik dosya, mount noktasi) */
#define E_EXIST             17      /* bu adda bir sey zaten var */
#define E_XDEV              18      /* iki ayri dosya sistemi arasinda tasinamaz */
#define E_NOTDIR            20      /* klasor degil */
#define E_ISDIR             21      /* klasor (dosya islemi yapilamaz) */
#define E_INVAL             22      /* gecersiz arguman */
#define E_MFILE             24      /* gorevin butun fd'leri dolu */
#define E_FBIG              27      /* dosya en buyuk boyu asiyor */
#define E_NOSPC             28      /* diskte yer (blok ya da inode) kalmadi */
#define E_ROFS              30      /* salt okunur dosya sistemi */
#define E_NAMETOOLONG       36      /* ad ya da yol cok uzun */
#define E_NOSYS             38      /* boyle bir cagri yok / henuz yazilmadi */
#define E_NOTEMPTY          39      /* klasor bos degil */

/* Dosya sistemine ayrilan flash sektorleri (drivers/flash.S; RM0090 tablo "Flash module
 * organization": sektor 10 ve 11, her biri 128 KB). Program kodu buraya tasmaz
 * (termos.ld: FLASH uzunlugu 768 KB = sektor 0-9). */
#define FLASH_FS_SECTOR_A   10
#define FLASH_FS_SECTOR_B   11
#define FLASH_FS_ADDR_A     0x080C0000
#define FLASH_FS_ADDR_B     0x080E0000
#define FLASH_FS_SECTOR_SIZE 0x20000

/* Sabit bloklu bellek ayirici (kernel/kmem.S) */
#define KMEM_BLOCK_SIZE     512
#define KMEM_BLOCK_SHIFT    9       /* log2(KMEM_BLOCK_SIZE) */
#define KMEM_BLOCKS         64      /* toplam 32 KB; kullanim haritasi 2 sozcuk */

/* tty kipleri (sys_tty_mode) */
#define TTY_MODE_CANON      0       /* satir tamponlu, yankili */
#define TTY_MODE_RAW        1       /* her tus aninda, yankisiz */

/* Bellek bolgeleri (termos.ld ile ayni); sistem cagrisi isaretci denetimi icin */
#define MEM_FLASH_BASE      0x08000000
#define MEM_FLASH_SIZE      0x00100000
#define MEM_RAM_BASE        0x20000000
#define MEM_RAM_SIZE        0x00020000
#define MEM_CCM_BASE        0x10000000
#define MEM_CCM_SIZE        0x00010000

/* Istisna cercevesi (islemcinin gorev yiginina koydugu 8 sozcuk) ofsetleri */
#define HWF_R0              0
#define HWF_R12             16
#define HWF_LR              20
#define HWF_PC              24
#define EXC_RETURN_PSP_BIT  0x04    /* bit 2 = 1 ise istisna PSP kullanan koddan geldi */
#define CONTROL_NPRIV       1       /* bit 0 = 1: thread modu ayricaliksiz */

/* Istisna donus degeri: thread modu, PSP, FPU cercevesi yok */
#define EXC_RETURN_THREAD_PSP   0xFFFFFFFD
#define EXC_RETURN_NO_FPU_BIT   0x10    /* bit 4 = 0 ise yiginda FPU cercevesi var */
#define XPSR_THUMB              0x01000000
#define CONTROL_USE_PSP         2

#endif /* KERNEL_LAYOUT_H */
