/*
 * stm32f407_regs.inc — assembly dosyalari icin register adresleri ve bit maskeleri
 *
 * Yalnizca .S dosyalari include eder (C tarafi bunu kullanmaz).
 * Kaynak: RM0090 (STM32F405/407 referans kilavuzu) ve PM0214 (Cortex-M4
 * programlama kilavuzu). Her tanimin yaninda bolum numarasi var.
 *
 * DIKKAT: Adresler, ofsetler ve bit konumlari YZ tarafindan bellekten yazildi
 * ve derlenen kodun kartta calismasiyla dolayli olarak sinandi. Bolum
 * numaralari PDF ile tek tek karsilastirilmadi ("dogrulanmadi"); surumler
 * arasinda bir-iki kayabilir.
 */

/* ---- Cevre birimi taban adresleri (RM0090 bolum 2.3, bellek haritasi) ---- */
.equ RCC_BASE,          0x40023800
.equ FLASH_R_BASE,      0x40023C00
.equ GPIOA_BASE,        0x40020000
.equ GPIOB_BASE,        0x40020400
.equ GPIOD_BASE,        0x40020C00
.equ SPI2_BASE,         0x40003800

/* ---- RCC (RM0090 bolum 7.3) ---- */
.equ RCC_CR,            0x00            /* 7.3.1  saat kontrol */
.equ RCC_PLLCFGR,       0x04            /* 7.3.2  PLL ayarlari */
.equ RCC_CFGR,          0x08            /* 7.3.3  saat secimi ve bolucular */
.equ RCC_AHB1ENR,       0x30            /* 7.3.10 AHB1 cevre birimi saatleri */
.equ RCC_APB1ENR,       0x40            /* 7.3.13 APB1 cevre birimi saatleri */
.equ RCC_APB2ENR,       0x44            /* 7.3.14 APB2 cevre birimi saatleri */
.equ RCC_APB2ENR_SYSCFGEN, (1 << 14)

.equ RCC_CR_HSEON,      (1 << 16)
.equ RCC_CR_HSERDY,     (1 << 17)
.equ RCC_CR_PLLON,      (1 << 24)
.equ RCC_CR_PLLRDY,     (1 << 25)

/* PLL: 8 MHz HSE / M(8) = 1 MHz; x N(336) = 336 MHz; / P(2) = 168 MHz; / Q(7) = 48 MHz
 * PLLM [5:0] = 8, PLLN [14:6] = 336, PLLP [17:16] = 00 (/2), PLLSRC [22] = 1 (HSE),
 * PLLQ [27:24] = 7 */
.equ RCC_PLLCFGR_168M,  (8 | (336 << 6) | (0 << 16) | (1 << 22) | (7 << 24))

/* CFGR: HPRE [7:4] = 0 (AHB /1 = 168 MHz), PPRE1 [12:10] = 101 (APB1 /4 = 42 MHz),
 * PPRE2 [15:13] = 100 (APB2 /2 = 84 MHz) */
.equ RCC_CFGR_PRESC,    ((5 << 10) | (4 << 13))
.equ RCC_CFGR_SW_PLL,   (2 << 0)        /* SW  [1:0] = 10: sistem saati PLL */
.equ RCC_CFGR_SWS_MASK, (3 << 2)        /* SWS [3:2]: su an kullanilan kaynak */
.equ RCC_CFGR_SWS_PLL,  (2 << 2)

.equ RCC_AHB1ENR_GPIOBEN, (1 << 1)
.equ RCC_AHB1ENR_GPIODEN, (1 << 3)
.equ RCC_APB1ENR_SPI2EN,  (1 << 14)
.equ RCC_AHB1ENR_CCMDATARAMEN, (1 << 20)   /* CCM RAM saati (reset'te zaten acik) */

/* ---- FLASH arayuzu (RM0090 bolum 3.9) ---- */
.equ FLASH_ACR,         0x00            /* 3.9.1 erisim kontrol */
/* 168 MHz, 2,7-3,6 V: 5 bekleme cevrimi (RM0090 tablo "Number of wait states").
 * LATENCY [2:0] = 5, PRFTEN [8], ICEN [9], DCEN [10] */
.equ FLASH_ACR_168M,    (5 | (1 << 8) | (1 << 9) | (1 << 10))
.equ FLASH_ACR_DCEN,    (1 << 10)       /* veri onbellegi acik */
.equ FLASH_ACR_DCRST,   (1 << 12)       /* veri onbellegini sifirla (yalnizca DCEN = 0 iken) */
/* Asagidaki ofset ve bitler ST CMSIS basligi stm32f407xx.h ile karsilastirildi (2026-12-02).
 * RM0090'daki alt bolum numaralari (3.9.x) ayrica dogrulanmadi. */
.equ FLASH_KEYR,        0x04            /* 3.9 anahtar yazmaci (kilidi acar) */
.equ FLASH_SR,          0x0C            /* 3.9 durum */
.equ FLASH_CR,          0x10            /* 3.9 kontrol */
.equ FLASH_KEY1,        0x45670123      /* RM0090 3.9 FLASH_KEYR aciklamasi; CMSIS basliginda yok */
.equ FLASH_KEY2,        0xCDEF89AB
.equ FLASH_SR_BSY,      (1 << 16)       /* islem suruyor */
/* hata bayraklari: OPERR [1], WRPERR [4], PGAERR [5], PGPERR [6], PGSERR [7] */
.equ FLASH_SR_ERRORS,   ((1 << 1) | (1 << 4) | (1 << 5) | (1 << 6) | (1 << 7))
.equ FLASH_CR_PG,       (1 << 0)        /* programlama */
.equ FLASH_CR_SER,      (1 << 1)        /* sektor silme */
.equ FLASH_CR_SNB_SHIFT, 3              /* [6:3] silinecek sektor numarasi */
.equ FLASH_CR_PSIZE_32, (2 << 8)        /* [9:8] = 10: 32 bitlik yazma (2,7-3,6 V) */
.equ FLASH_CR_STRT,     (1 << 16)       /* silmeyi baslat */
.equ FLASH_CR_LOCK,     (1 << 31)       /* 1 = kontrol yazmaci kilitli */

/* ---- GPIO (RM0090 bolum 8.4) ---- */
.equ GPIO_MODER,        0x00            /* 8.4.1  mod: 00 giris, 01 cikis, 10 AF, 11 analog */
.equ GPIO_OTYPER,       0x04            /* 8.4.2  cikis tipi: 0 push-pull, 1 open-drain */
.equ GPIO_OSPEEDR,      0x08            /* 8.4.3  hiz */
.equ GPIO_PUPDR,        0x0C            /* 8.4.4  00 yok, 01 pull-up, 10 pull-down */
.equ GPIO_IDR,          0x10            /* 8.4.5  giris verisi */
.equ GPIO_ODR,          0x14            /* 8.4.6  cikis verisi */
.equ GPIO_BSRR,         0x18            /* 8.4.7  bit set [15:0] / reset [31:16] (atomik) */
.equ GPIO_AFRL,         0x20            /* 8.4.9  alternatif fonksiyon, pin 0-7 */
.equ GPIO_AFRH,         0x24            /* 8.4.10 alternatif fonksiyon, pin 8-15 */

/* ---- SPI (RM0090 bolum 28.5) ---- */
.equ SPI_CR1,           0x00            /* 28.5.1 */
.equ SPI_CR2,           0x04            /* 28.5.2 */
.equ SPI_SR,            0x08            /* 28.5.3 */
.equ SPI_DR,            0x0C            /* 28.5.4 */

.equ SPI_CR1_MSTR,      (1 << 2)        /* master */
.equ SPI_CR1_BR_SHIFT,  3               /* BR [5:3]: fPCLK / 2^(BR+1) */
.equ SPI_CR1_BR_MASK,   (7 << 3)
.equ SPI_CR1_SPE,       (1 << 6)        /* SPI acik */
.equ SPI_CR1_SSI,       (1 << 8)        /* ic NSS seviyesi */
.equ SPI_CR1_SSM,       (1 << 9)        /* yazilimsal NSS yonetimi */
/* CPOL [1] = 0, CPHA [0] = 0 (mod 0), LSBFIRST [7] = 0, DFF [11] = 0 (8 bit) */

.equ SPI_SR_RXNE,       (1 << 0)        /* alma tamponu dolu */
.equ SPI_SR_TXE,        (1 << 1)        /* gonderme tamponu bos */
.equ SPI_SR_BSY,        (1 << 7)        /* aktarim suruyor */

/* ---- SYSCFG (RM0090 bolum 9.2) ve EXTI (bolum 12.3) ---- */
.equ SYSCFG_BASE,       0x40013800
.equ SYSCFG_EXTICR3,    0x10            /* 9.2.5 EXTI8..11 hangi porttan: 4'er bit */
.equ EXTI_BASE,         0x40013C00
.equ EXTI_IMR,          0x00            /* 12.3.1 kesme maskesi (1 = acik) */
.equ EXTI_RTSR,         0x08            /* 12.3.3 yukselen kenarda tetikle */
.equ EXTI_FTSR,         0x0C            /* 12.3.4 dusen kenarda tetikle */
.equ EXTI_PR,           0x14            /* 12.3.6 bekleyen kesme (1 yazinca silinir) */
.equ EXTI_PORT_B,       1               /* EXTICR alan degeri: port B */

/* ---- NVIC (PM0214 4.3) ---- */
.equ NVIC_ISER0,        0xE000E100      /* kesme acma: IRQ n -> ISER[n / 32], bit n % 32 */
.equ NVIC_IPR0,         0xE000E400      /* oncelik: IRQ n icin 1 bayt (ust 4 bit gecerli) */
.equ IRQ_EXTI15_10,     40              /* RM0090 tablo "Vector table": EXTI hat 10..15 */

/* ---- Cekirdek cevre birimleri (PM0214) ---- */
.equ SYST_CSR,          0xE000E010      /* PM0214 4.5.1 SysTick kontrol/durum */
.equ SYST_RVR,          0xE000E014      /* PM0214 4.5.2 yeniden yukleme degeri */
.equ SYST_CVR,          0xE000E018      /* PM0214 4.5.3 o anki deger */
.equ SYST_CSR_ENABLE,    (1 << 0)
.equ SYST_CSR_TICKINT,   (1 << 1)       /* sayac 0 olunca kesme uret */
.equ SYST_CSR_CLKSOURCE, (1 << 2)       /* 1 = islemci saati */
.equ SYST_CSR_COUNTFLAG, (1 << 16)      /* sayac 0 oldu (okuyunca silinir) */

.equ SCB_ICSR,          0xE000ED04      /* PM0214 4.4.3 kesme kontrol/durum */
.equ SCB_ICSR_PENDSVSET, (1 << 28)      /* PendSV'yi beklemeye al */
.equ SCB_SHPR3,         0xE000ED20      /* PM0214 4.4.8 [23:16] PendSV, [31:24] SysTick onceligi */
.equ SCB_SHPR3_LOWEST,  0xF0F00000      /* ikisi de en dusuk oncelik (F407: 4 bit) */
.equ SCB_AIRCR,         0xE000ED0C      /* PM0214 4.4.5 uygulama kesme / reset kontrol (bolum no dogrulanmadi) */
.equ SCB_AIRCR_SYSRESET, 0x05FA0004     /* VECTKEY (0x05FA << 16) | SYSRESETREQ (bit 2): sistemi resetle */
.equ SCB_CFSR,          0xE000ED28      /* PM0214 4.4.10 hata durumu: MMFSR [7:0], BFSR [15:8], UFSR [31:16] */
.equ SCB_CFSR_IACCVIOL,    (1 << 0)
.equ SCB_CFSR_DACCVIOL,    (1 << 1)
.equ SCB_CFSR_IBUSERR,     (1 << 8)
.equ SCB_CFSR_PRECISERR,   (1 << 9)
.equ SCB_CFSR_IMPRECISERR, (1 << 10)
.equ SCB_CFSR_UNSTKERR,    (1 << 11)
.equ SCB_CFSR_STKERR,      (1 << 12)
.equ SCB_CFSR_UNDEFINSTR,  (1 << 16)
.equ SCB_CFSR_INVSTATE,    (1 << 17)
.equ SCB_CFSR_INVPC,       (1 << 18)
.equ SCB_CFSR_NOCP,        (1 << 19)
.equ SCB_CFSR_UNALIGNED,   (1 << 24)
.equ SCB_CFSR_DIVBYZERO,   (1 << 25)
.equ SCB_HFSR,          0xE000ED2C      /* PM0214 4.4.14 HardFault durumu: bit 30 FORCED (bolum no dogrulanmadi) */
.equ SCB_MMFAR,         0xE000ED34      /* PM0214 4.4.15 bellek yonetimi hata adresi (bolum no dogrulanmadi) */
.equ SCB_BFAR,          0xE000ED38      /* PM0214 4.4.16 veri yolu hata adresi (bolum no dogrulanmadi) */
.equ SCB_CPACR,         0xE000ED88      /* PM0214 4.6.1 yardimci islemci erisimi */
.equ SCB_CPACR_FPU,     (0xF << 20)     /* CP10 + CP11 tam erisim */
/* Cevrim sayaci (ARMv7-M Architecture Reference Manual C1.6.5 DEMCR, C1.8 DWT).
 * Adresler bellekten yazildi; kartta olculen sure makul cikarsa dogrulanmis sayilir. */
.equ SCB_DEMCR,         0xE000EDFC
.equ SCB_DEMCR_TRCENA,  (1 << 24)       /* DWT birimini ac */
.equ DWT_BASE,          0xE0001000
.equ DWT_CTRL,          0x00
.equ DWT_CYCCNT,        0x04
.equ DWT_CTRL_CYCCNTENA, (1 << 0)

/* ---- Kart (STM32F407G-DISC1) ---- */
.equ HSI_HZ,            16000000
.equ SYSCLK_HZ,         168000000
