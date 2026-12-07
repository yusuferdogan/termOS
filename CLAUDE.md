# CLAUDE.md — TermOS: STM32 + FPGA Terminal Bilgisayar

Bu dosya projenin anayasasıdır. Her oturumda önce bunu oku. Bir karar burada
yazandan farklı olacaksa önce kullanıcıya sor, onay gelirse bu dosyayı güncelle.

## 1. Proje özeti

İki karttan oluşan küçük bir "retro bilgisayar":

- **STM32F407G-DISC1** → CPU. Üzerinde kendi yazdığımız mini işletim sistemi
  (preemptive çekirdek + shell) çalışır.
- **A-C4E6 FPGA kartı (Cyclone IV EP4CE10E22C8N)** → "metin GPU'su". VGA monitöre
  80x30 karakterlik renkli metin ekranı üretir, PS/2 klavyeyi okur.
- İki kart **SPI** ile konuşur. Sonuç: monitör + klavye ile kullanılan bir terminal OS.

Bu proje "Üretken Yapay Zeka ve Prompt Mühendisliği" dersi ödevidir. Kodun
tamamı Claude Code ile yazılır; **YZ kullanım süreci de değerlendirilir**, bu yüzden
prompt günlüğü (bölüm 8) kodun kendisi kadar önemlidir.

## 2. Sistem mimarisi

```
 PS/2 klavye ──► ┌──────────────── FPGA (A-C4E6) ────────────────┐
                 │ ps2_rx ─► key_fifo ──┐                         │
 PC seri port ─► │ uart_rx ─────────────┘ (ikinci giriş, opsiyonel)│
                 │                      │                         │
                 │ spi_slave ◄──────────┼── cmd_decoder ─► text_ram│
                 │    ▲  │ MISO=tuş     │                 attr_ram │──► VGA monitör
                 │    │  ▼              ▼                 font_rom │   640x480@60
                 └────┼──────── KEY_IRQ ─────────── text_renderer ─┘
                      │  SPI (mod 0, ~5 MHz)       │
                 ┌────┴──────── STM32F407 ─────────▼───────────────┐
                 │ drivers: gpu(SPI2), kbd(EXTI), led, button, accel│
                 │ kernel : scheduler, sleep, mutex, semafor, kuyruk│
                 │ apps   : shell, top, snake, accel demo           │
                 └──────────────────────────────────────────────────┘
```

### 2.1 FPGA tarafı ("GPU")

| Modül | Görev |
|---|---|
| `vga_timing` | 640x480@60. 50 MHz saatten 2'ye bölünmüş **pixel enable** (ayrı saat üretme). H: 640/16/96/48 (toplam 800), V: 480/10/2/33 (toplam 525), senkronlar negatif polarite. |
| `text_renderer` | 80x30 hücre, hücre 8x16 piksel. text_ram'den karakter, attr_ram'den renk, font_rom'dan satır okur. Pipeline gecikmesini hsync/vsync'i de geciktirerek dengeler. |
| `text_ram` | 2400 hücre × 16 bit, çift portlu M9K RAM (okuma portu renderer, yazma portu cmd_decoder). Hücre = `{attr[7:0], karakter[7:0]}`, adres = satır × 80 + sütun; karakter ve renk tek yazmayla güncellenir (ayrı `attr_ram` yok). Attr: `[6:4]` arka plan, `[2:0]` yazı rengi; bit 2 = kırmızı, bit 1 = yeşil, bit 0 = mavi (klasik PC sırası; ANSI numaralarına çeviri tty'de). `[7]` ve `[3]` bu kartta kullanılmaz. Açılış içeriği `tools/make_bootscreen.py` ile üretilir. |
| `font_rom` | 256 karakter × 16 satır = 4 KB. Font: **Spleen 8x16** (BSD 2-Clause, `docs/FONT_LICENSE.md`), yerleşim **CP437** (kutu çizme / blok karakterleri 0xB0–0xDF). İçerik `tools/font2hex.py` ile üretilen `font8x16.hex` dosyasından `$readmemh` ile yüklenir (`.mif` değil: aynı dosyayı hem simülasyon hem Quartus okur). |
| `spi_slave` | Mod 0 (CPOL=0, CPHA=0), MSB önce. SCK/MOSI/NSS 50 MHz ile **2 FF senkronize edilip örneklenir** (ayrı clock domain yok; bu yüzden SCK ≤ 6 MHz). STATUS cevabı dışındaki her baytta MISO'dan tuş FIFO'sunun başı gönderilir (boşsa 0x00); FIFO yalnızca NOP ile ilerler (bölüm 3). MISO, yükselen kenar örneklendikten 2–3 saat çevrimi sonra bir sonraki bite geçer (master'a neredeyse tam periyot kurulum süresi kalır). NSS pasifken MISO yüksek empedans; SPI girişlerinde FPGA içi zayıf pull-up var (STM32 bağlı değilken rastgele komut oluşmasın). |
| `cmd_decoder` | SPI bayt akışını komutlara çevirir (bölüm 3). Durum makinesi + saat başına 1 hücre yazan doldurma motoru (CLEAR, SCROLL, FILL_RECT). Koordinatlar mantıksaldır; bellekteki satır = (y + scroll ofseti) mod 30. |
| `ps2_rx` | PS/2 saat/veri senkronizasyonu (2 FF) ve saat filtresi (~5 µs), saatin düşen kenarında örnekleme, 11 bitlik çerçeve; başlangıç, tek parite ve bitiş denetimi (hatalı çerçeve atılır); yarım çerçevede 2 ms zaman aşımı. Ham **scancode** üretir (set 2). Çeviri STM32'de yapılır. FPGA hatları **yalnızca dinler**, klavyeye komut göndermez (Caps Lock ışığı yanmaz). |
| `key_fifo` | 16 baytlık FIFO. Boş değilse `KEY_IRQ` = 1. Doluyken gelen yeni bayt atılır. |
| `uart_rx` (opsiyonel) | PC'den gelen ASCII baytları özel önekle (0xF0'dan farklı, ör. 0xE5 + bayt) FIFO'ya koyar. Kartın seri portu RS232 seviyesinde olabilir, STM32'ye **doğrudan bağlanmaz**. |
| `buzzer` çıkışı | Buzzer (BELL, PIN_141) bu kartta FPGA'dan tamamen susturulamıyor (0 = en yüksek, boşta = orta, 1 = en zayıf ses). `top` pini sürekli 1'de tutar (`BUZZER_OFF`); kalan ses donanımda çözülür (bkz. `docs/PIN_CHECKLIST.md`). |
| `test_pattern` | Aşama 1'in renk çubukları. K5 "DEV-OE" (PIN_86) basılıyken metin yerine gösterilir; monitörde "sinyal var mı" sorusunu metin modundan ayırmak için. |
| `led` çıkışı | Kalp atışı: kart üstü LED1 (PIN_84, 0 = yanar) 1 Hz yanıp söner. Monitör olmadan FPGA'nın yüklendiğini ve saatin çalıştığını gösterir. |
| GPU özellikleri | Donanımsal scroll (başlangıç satırı ofseti, dairesel tampon; bellek kopyalanmaz), imleç (blok: hücrede yazı ve arka plan rengi yer değiştirir; mod 2'de 16 karede bir durum değiştirir, ~1,9 Hz), ekranı tek komutla temizleme. Üçü de Aşama 3'te yapıldı. |

**Renk:** Kartın VGA çıkışı kart baskısına göre **kanal başına 1 bit** (8 renk); attr'nin
alt 3 biti kullanılır, `COLOR_BITS = 1`. Kod `COLOR_BITS` parametresini yine de
desteklemeli. Pinler ve doğrulama durumu: `docs/PIN_CHECKLIST.md`.

**Dil:** GPU'nun tamamı **Verilog-2001** ile elle yazılır. VHDL, HLS, Nios II ya
da hazır Quartus IP çekirdeği (MegaWizard RAM/FIFO/PLL dahil) kullanılmaz. RAM ve
ROM'lar Quartus'un M9K'ya çıkarabileceği inference kalıplarıyla yazılır.

### 2.1.1 Grafik modu ve 3D küp (`cube` komutu)

Tam çözünürlüklü framebuffer sığmaz (EP4CE10: 46 adet M9K ≈ 51 KB). Bu yüzden
**düşük çözünürlüklü, çift tamponlu** bir grafik katmanı eklenir:

- **Çözünürlük:** 160x120, piksel başına 4 bit (palet indeksi), her piksel ekranda
  4x4 büyütülür. Tampon başına 9,6 KB, iki tampon (ön/arka) ≈ 17 M9K.
- **Modlar:** 0 = sadece metin, 1 = sadece grafik, 2 = grafik + metin bindirme
  (boşluk olmayan karakterler grafiğin üstüne çizilir; FPS ve "q: çıkış" için).
- **Rasterizer (donanım):** Arka tampona çizer, 50 MHz'de saat başına 1 piksel:
  - `GFX_CLEAR`: arka tamponu tek renge boyar (~0,4 ms).
  - `LINE`: Bresenham çizgi.
  - `TRI`: düz renkli dolu üçgen (sınır kutusu + kenar fonksiyonları, artımlı
    toplama ile; çarpıcı gerekmez). Kenar paylaşan üçgenlerde boşluk/çift çizim
    olmaması için "top-left" doldurma kuralı uygulanır.
  - `SWAP`: bir sonraki vsync'te ön/arka tamponu değiştirir (yırtılma olmaz).
- **Komut FIFO'su:** Rasterizer bir üçgeni yüzlerce mikrosaniyede çizerken SPI yeni
  komut gönderebilir. Bu yüzden 256 baytlık bir komut FIFO'su vardır. STM32,
  `GFX_STATUS` ile FIFO doluluğunu ve bekleyen SWAP'ı kontrol etmeden FIFO'yu taşırmaz.
- **İş bölümü (gerçek GPU'lardaki gibi):** STM32 = köşe noktası işleme (3D döndürme,
  perspektif izdüşümü, arka yüz eleme), FPGA = rasterleştirme ve görüntüleme.
- **`cube` uygulaması (STM32):** 8 köşe, 6 yüz × 2 üçgen. FPU ile X ve Y eksenleri
  etrafında döndürme, perspektif izdüşümü, arka yüz eleme (izdüşümü alınmış
  üçgenin 2D çapraz çarpımının işaretiyle; küp dışbükey olduğu için derinlik
  tamponu gerekmez). Her yüz sabit bir renkte: kırmızı, yeşil, mavi, sarı,
  camgöbeği, mor. Hedef 60 FPS, kare hızı SWAP ile senkronlanır.
  Seçenekler: `cube -w` tel kafes (LINE ile), `q` çıkış (metin moduna dön).
  Ok tuşları dönme hızını/yönünü değiştirir.
- **Erişim:** Uygulama grafik komutlarını `/dev/gfx` aygıt dosyasına `write()` ile
  paket olarak yazar ("her şey dosyadır" ilkesi). `/dev/gfx` açıkken tty ekrana çizmez.
- **Ekran koruyucu (opsiyonel):** Klavyeye 60 sn dokunulmazsa `cube` otomatik
  başlar, ilk tuşta metin ekranı geri gelir.

- **Aşama 14 kararları** (ayrıntı: `docs/GFX.md`): modüller `gfx_ram` (bir tampon; iki
  tane), `gfx_fifo`, `gfx_raster`, `gfx_mixer`. Komut FIFO'suna yazma **onaylıdır**: bir
  komut ya tümüyle girer ya hiç girmez (NSS yarıda yükselirse ya da FIFO dolarsa komut
  atılır). Üçgen köşeleri hangi sırayla verilirse verilsin çizilir; alanı 0 olan üçgen
  çizilmez. Mod 2'de boşluk olmayan hücreler **arka plan renkleriyle birlikte** grafiğin
  üstüne çizilir (imleç hücresi de). GFX_MODE FIFO'ya girmez, anında uygulanır. Piksel
  değerinin alt 3 biti renktir (bit 2 R, bit 1 G, bit 0 B); 4. bit bu kartta gösterilmez
  (Quartus belleğe de koymuyor). Küpte kamera uzaklığı 5, izdüşüm ölçeği 150 (küp her
  açıda ekranın içinde kalır); ek tuş `w` (tel kafes aç/kapa); `sin`/`cos` kendi
  polinomu. `/dev/gfx`: yazma = tam komutlar (0x10–0x14), okuma = çizim ve SWAP bitene
  kadar bekle; tek açılış; kapanınca metin modu; açıkken **başka görevlerin** tty çıktısı
  çizilmez (sahibi yazabilir: başlık satırı için gerekli).
- **Ekran koruyucu (Aşama 15 eki):** yalnızca **shell isteminde** çalışır: 60 sn
  (`CUBE_SAVER_MS`) tuş gelmezse `cube_saver()` küpü **mod 1**'de (yalnızca grafik) gösterir
  ve tty'ye hiçbir şey yazmaz; metin belleğine dokunulmadığı için ilk tuşta ekran (yarım
  yazılmış komut satırı dahil) olduğu gibi geri gelir. Uyandıran tuş yutulur. `edit`, `top`,
  `snake` çalışırken devreye girmez. FPGA cevap vermezse sessizce geçilir.

**FPGA bellek bütçesi (Quartus raporu, Aşama 14):**

| Blok | M9K |
|---|---|
| text_ram (2400 × 16 bit) | 7 |
| font_rom (4 KB) | 4 |
| Grafik ön + arka tampon (2 × 19200 × 3 bit) | 16 |
| Komut FIFO + tuş FIFO | 2 |
| **Toplam** | **29 / 46** (mantık elemanı 2282 / 10320, Fmax 76 MHz) |

### 2.2 STM32 tarafı (TermOS)

- **Dil bölümü (ZORUNLU):**
  - **ARM Thumb-2 assembly** (GNU as, `.S` dosyaları): açılış kodu ve vektör tablosu,
    saat kurulumu, **çekirdeğin tamamı** (zamanlayıcı, bağlam değişimi/PendSV, SysTick,
    SVC girişi ve dağıtıcısı, `os_sleep/yield`, mutex, semafor, mesaj kuyruğu, sabit
    bloklu bellek ayırıcı, hata/panik işleyicileri) ve **bütün sürücüler** (gpio, spi,
    gpu, gfx, kbd, flash, led, button, accel).
  - **C (C11):** tty/ANSI, VFS, devfs, procfs, TermFS, snapshot mantığı, syscall
    kütüphanesi, shell, edit, top, cube ve diğer uygulamalar.
  - Sınır: C, assembly fonksiyonlarını AAPCS çağrı kuralıyla çağırır; her assembly
    fonksiyonunun C prototipi `include/` altında bir başlıkta durur.
- **Araç zinciri:** `arm-none-eabi-gcc` (C ve `.S`) + Makefile. **HAL yok.**
  C tarafı CMSIS başlıklarını kullanabilir; assembly tarafı register adreslerini
  `include/stm32f407_regs.inc` dosyasındaki `.equ` tanımlarından alır (değerler
  RM0090 referans kılavuzundan, her birinin yanına bölüm numarası yazılır).
  Yükleme: kart üstü ST-LINK ile `st-flash` veya OpenOCD.
- **Saat:** 8 MHz HSE → PLL → 168 MHz SYSCLK, APB1 42 MHz, APB2 84 MHz.
- **Çekirdek:**
  - En fazla 8 görev, statik TCB ve statik yığınlar (varsayılan 1 KB; shell ve
    editör 2 KB).
  - SysTick 1 kHz tick; bağlam değişimi **PendSV** (en düşük öncelik) ile.
  - Öncelikli round-robin: 4 öncelik (0 boşta … 3 yüksek), aynı öncelikte 10 ms'lik
    zaman dilimi. `os_sleep(ms)`, `os_yield()`, mutex (iç içe kilit ve öncelik
    mirası yok), sayan semafor, 32 bitlik sözcüklerden oluşan mesaj kuyruğu.
    Boşta görevi `WFI` yapar. Ayrıntı ve bağlam değişimi diyagramı: `docs/KERNEL.md`.
  - Aşama 5 kararları: sabit bloklu ayırıcı (`kmem_alloc`) ilk
    kullanıcısı olan VFS ile birlikte Aşama 8'de yazılır; `ktest` her
    açılışta otomatik çalışır (test mantığı C'de, yazmaç bütünlüğü testi
    assembly'de).
  - Aşama 7 kararları: ayrıcalık görev başınadır (`os_task_create`'e
    `prio | OS_TASK_USER`; CONTROL biti bağlamla birlikte saklanır). Çekirdek
    görevleri (klavye, init, boşta, ktest) ayrıcalıklı kalır. `SVC_Handler` işi
    kendisi yapmaz: görevi ayrıcalıklı thread moduna alıp `k_svc_enter`'a
    yönlendirir ("sıçrama tahtası"), böylece engelleyen çağrılar mevcut
    uyutma kodunu kullanır. Tampon alan çağrılarda basit adres aralığı denetimi
    (`-E_FAULT`). MPU yok: bellek koruması sağlanmaz. Ayrıntı: `docs/KERNEL.md` bölüm 7.
  - FPU bağlamı: tembel yığınlama açık, EXC_RETURN'e göre FPU yazmaçlarını sakla.
  - Yığın taşması kontrolü (yığın sonunda kanarya değeri).
  - HardFault olursa ekrana "panik ekranı" (mavi arka plan, yazmaç dökümü).
  - Aşama 13 kararları (ayrıntı: `docs/PANIC.md`): `kernel/panic.S` HardFault, BusFault,
    UsageFault ve MemManage'i tek yerde karşılar; hangi görev olursa olsun **bütün sistem
    durur** (MPU yok, yalnızca görevi öldürmek güvenli değil). Döküm önce RAM'deki
    `k_panic_text`'e, sonra GPU kilidi alınmadan ekrana yazılır; dört LED yanar; çıkış
    yalnızca RESET. Yığın taşması eskisi gibi PendSV'de yakalanır (panik ekranı açmaz).
    Görev başına CPU sayacı: `k_task_ticks` (SysTick'te örnekleme, TCB'ye dokunulmadı),
    `/proc/tasks`'ta `CPU(ms)` sütunu. Yeni çağrılar: `reboot` (19), `panic` (20),
    `poll` (21; sürelı tuş bekleme, `tty_poll`). Yanıp sönen imleç Aşama 3/7'den beri var.
- **Sürücüler:** `gpu` (SPI2 + mutex; tüm ekran erişimi buradan), `kbd`
  (KEY_IRQ → EXTI11 → semafor → yüksek öncelikli klavye görevi → karakter kuyruğu;
  kesme içinde SPI kullanılmaz. Scancode set 2 → ASCII, ABD düzeni; Shift, Ctrl,
  Caps Lock, oklar, Home/End, Delete, PgUp/PgDn; özel tuş kodları `kernel_layout.h`'de.
  **Hata ayıklama girişi** (PS/2 klavye yokken, 2026-12-02): `tools/termkey.py` PC'de basılan
  tuşları OpenOCD/ST-LINK ile RAM'deki `kbd_inject` kutusuna yazar; klavye görevi kutuyu
  20 ms'de bir yoklar ve karakterleri aynı kuyruğa koyar. Araç her erişimde işlemciyi ~25 ms durdurur: işlemci çalışırken ST-LINK RAM'in ilk 16 KB'ının ötesini doğru okumuyor (ölçüldü 2026-12-02, nedeni bilinmiyor; hata ayıklayıcıyla RAM okurken de önce `halt`). PS/2 yolunun yerine geçmez,
  yanında durur), `flash` (sektör silme/yazma), `led`,
  `button`, `accel` (kart üstü LIS3DSH, SPI1).
- **Uygulamalar:** `shell`, `edit` (metin editörü), `top`, `cube`, `snake`.
  Ayrıntılar bölüm 2.3'te.

### 2.3 TermOS işletim sistemi tasarımı

Katmanlar (alttan üste):

```
 Uygulamalar (ayrıcalıksız)  shell · edit · top · scriptler (/etc/rc)
 ─────────────── SVC sistem çağrısı sınırı ───────────────
 tty / konsol    satır disiplini (kanonik/ham) + ANSI ayrıştırıcı → gpu
 VFS             mount tablosu, dosya tanımlayıcıları (fd), yol çözümleme
   ├─ TermFS  "/"     RAM'de çalışan FS + flash snapshot
   ├─ devfs   "/dev"  gfx, led_*, accel, tty, null
   └─ procfs  "/proc" tasks, uptime, meminfo, fs
 Çekirdek        zamanlayıcı, senkronizasyon, sabit bloklu ayırıcı
 Sürücüler       gpu, kbd, led, button, accel, flash
```

#### 2.3.1 Ayrıcalık modeli ve sistem çağrıları (SVC)
- Çekirdek ve kesmeler **ayrıcalıklı** (MSP), uygulama görevleri **ayrıcalıksız
  thread modu** (PSP) çalışır (`CONTROL.nPRIV = 1`).
- Uygulamalar çekirdeğe yalnızca `svc #n` ile girer. SVC handler, numarayı yığına
  kaydedilmiş PC'nin 2 bayt gerisindeki komuttan okur; argümanlar R0–R3'te,
  dönüş değeri yığındaki R0'a yazılır.
- Kullanıcı tarafı ince bir kütüphane: `include/syscall.h` + `src/lib/syscall.S` (`sys_open`, ...).
  Numaralar `kernel_layout.h`'de `SYSNO_*`; hata kodları negatif döner (`-E_NOSYS`, `-E_BADF`,
  `-E_FAULT`, `-E_INVAL`). Henüz yazılmamış çağrılar `-E_NOSYS` döner.
- Engelleyen çağrılar (ör. tuş bekleyen `read`) görevi BLOCKED durumuna alır.
- Sistem çağrıları tablosu (numaralar sabit, değişirse burada güncelle):

| No | Çağrı | No | Çağrı |
|---|---|---|---|
| 0 | `exit()` | 9 | `mkdir(path)` |
| 1 | `sleep(ms)` | 10 | `unlink(path)` (boş klasör de) |
| 2 | `yield()` | 11 | `rename(old, new)` |
| 3 | `getpid()` | 12 | `stat(path, *st)` |
| 4 | `open(path, flags)` | 13 | `readdir(fd, *ent)` |
| 5 | `close(fd)` | 14 | `chdir(path)` / 15 `getcwd(buf, n)` |
| 6 | `read(fd, buf, n)` | 16 | `sync()` |
| 7 | `write(fd, buf, n)` | 17 | `tty_mode(mode)` (kanonik/ham) |
| 8 | `lseek(fd, off, whence)` | 18 | `uptime_ms()` |
| 19 | `reboot()` (kaydetmez, resetler) | 20 | `panic()` (bilerek hata) |
| 21 | `poll(fd, timeout_ms)` (1 okunabilir, 0 süre doldu) | | |

- Opsiyonel: MPU ile her görevin yığın sonuna koruma bölgesi.

#### 2.3.2 tty / konsol
- fd 0/1/2 her görevde `/dev/tty`'ye açık başlar.
- **Kanonik mod:** satır tamponlu, yankı (echo), backspace; Enter'da satır teslim.
  Shell bunu kullanır. **Ham mod:** her tuş anında, yankı yok. Editör/oyun kullanır.
- Özel tuşlar tek bayta eşlenir: oklar ve Ctrl+harf (Ctrl+S=0x13, Ctrl+Q=0x11 vb.).
- Çıkış tarafında ANSI alt kümesi ayrıştırılıp GPU komutlarına çevrilir:
  `ESC[2J` temizle, `ESC[H` / `ESC[r;cH` imleç konumu, `ESC[K` satır sonunu sil,
  `ESC[0m`, `ESC[30–37m`, `ESC[40–47m` renkler, `ESC[?25l/h` imleç gizle/göster.
  `\n`, `\r`, `\b`, `\t` ve satır sonunda otomatik scroll desteklenir.
- Uygulamalar GPU'yu **asla doğrudan** çağırmaz; sadece tty'ye yazar.
- Yapı (Aşama 7): `tty/ansi.c` (ayrıştırıcı), `tty/console.c` (imleç, renk, satır sonu,
  kaydırma; ek olarak `ESC[nA/B/C/D`, `ESC[2K`), `tty/ldisc.c` (satır disiplini; kanonik
  kipte Ctrl+U satırı siler, Ctrl+C satırı atar, oklar yok sayılır; satır en fazla 127
  karakter) donanımdan bağımsızdır ve `make test` ile PC'de sınanır; `tty/tty.c` bunları
  GPU ve klavye sürücüsüne bağlar. Satır disiplini ayrı görevde değil, okuyan görevin
  içinde çalışır. Aşama 8'e kadar fd 0/1/2 doğrudan tty'ye gider (VFS yok).

#### 2.3.3 VFS
- `struct vfs_ops { lookup, create, mkdir, unlink, rename, read, write,
  truncate, readdir, stat }`. Her FS bu tabloyu doldurur.
- Mount tablosu: en uzun önek eşleşmesi (`/dev/...` → devfs, gerisi → TermFS).
- Görev başına 8 fd; fd = {vnode, offset, flags}. Bayraklar: O_RDONLY, O_WRONLY,
  O_RDWR, O_CREAT, O_TRUNC, O_APPEND.
- Yol çözümleme: mutlak ve göreli yollar, `.` ve `..`, görev başına çalışma dizini.
  Ad en fazla 27 karakter, yol en fazla 128 karakter.
- **devfs:** `gfx` (grafik komut paketleri, bkz. 2.1.1 ve `docs/GFX.md`; Aşama 14'te `vfs_ops`'a isteğe bağlı `open`/`close` kancaları eklendi), `led_green|orange|red|blue` (yaz "on"/"off", oku durum),
  `accel` (oku "x y z"), `tty`, `null`.
- **procfs** (salt okunur, okunduğunda metin üretir): `tasks`, `uptime`,
  `meminfo`, `fs` (blok kullanımı, son sync sırası). `ps` ve `df` komutları
  bu dosyaları okuyarak çalışır.
- **Aşama 8 kararları** (ayrıntı: `docs/VFS.md`): `vfs/vfs.c` donanımdan bağımsızdır,
  görev numarasını argüman alır ve `make test` ile PC'de sınanır; çağrıların çekirdek
  tarafı ve işaretçi denetimi `vfs/sys_file.c`'de. Dosya sistemleri dosyalarını 32 bitlik
  `ino` ile tanıtır; aygıtlarda (`FS_TYPE_DEV`) konum tutulmaz. Mount noktaları yalnızca
  kökün hemen altındadır. `vfs_ops`'ta şimdilik `lookup, read, write, truncate, readdir,
  stat` vardı; `create, mkdir, unlink, rename` Aşama 9'da TermFS ile eklendi. `kmem_alloc`:
  64 × 512 bayt, bit haritalı. Ertelenenler: `/dev/accel` (sürücüsüyle birlikte),
  `/dev/gfx` (Aşama 14). Hata kodları Linux numaralarıyla (`E_NOENT` 2, ...).
  (Aşama 11'e kadar komutlar geçici `apps/demo.c`'deydi; şimdi shell'de.)

#### 2.3.4 TermFS (kendi dosya sistemimiz)
Fikir: FS **tamamen RAM'de** bir "disk görüntüsü" olarak yaşar; kalıcılık,
bu görüntünün flash'a **snapshot** olarak yazılmasıyla sağlanır.

- **Görüntü:** CCM RAM'de 48 KB (`0x10000000`), 512 baytlık 96 blok:

```
 blok 0     süper blok: magic "TMFS", sürüm, blok sayısı, inode sayısı, kök inode
 blok 1     blok bitmap'i (hangi veri blokları dolu)
 blok 2–5   inode tablosu: 64 inode × 32 bayt
 blok 6–95  veri blokları (90 × 512 B ≈ 45 KB)
```
- **Inode (32 B):** tür (boş/dosya/klasör), boyut, 12 doğrudan blok numarası
  (uint16) → en büyük dosya 6 KB. Zaman damgası yok (kartta RTC kristali yok).
- **Klasör:** veri blokları 32 baytlık girdilerden oluşur: `{inode uint16, ad[28], pad}`.
  Kök klasör inode 0. Her klasörde `.` ve `..` girdileri vardır.
- **Kalıcılık (snapshot):**
  - Flash sektör 10 (`0x080C0000`) ve sektör 11 (`0x080E0000`), her biri 128 KB,
    **yalnızca FS'e ayrılır**. Linker script FLASH uzunluğunu **768 KB** yapar
    ki kod bu sektörlere taşmasın.
  - Snapshot = başlık `{magic "TSNP", sıra no (uint32), uzunluk, CRC32}` + görüntü.
  - `sync`: daha eski sıra numaralı sektörü sil, görüntüyü yaz, geri okuyup
    doğrula, en son başlığı yaz (başlık en son yazılır, yarım yazım geçersiz kalır).
  - Açılış: iki sektörün başlık + CRC'sini kontrol et, geçerli olan en yeni
    snapshot'ı yükle. İkisi de geçersizse **formatla** ve varsayılan dosyaları oluştur.
  - Otomatik sync: görüntü "kirli" ise ve son yazmadan beri en az 30 sn geçtiyse
    (flash ömrü ~10 bin silme/sektör; sık yazma yok).
  - Uyarı: tek bankalı flash'ta sektör silinirken flash'tan kod okuma durur, OS
    1–2 sn kadar donabilir (VGA görüntüsü FPGA'da olduğu için ekran bozulmaz).
    Sync sırasında durum satırında "syncing..." göster. Süreyi ölç ve belgele.
- **Taşınabilir çekirdek:** TermFS'in mantığı (`fs/termfs.c`) donanımdan bağımsız
  yazılır; blok erişimi ve flash işlemleri bir arayüzden geçer. Böylece **PC'de
  gcc ile birim testi** yapılır (formatla, yaz/oku, klasör, dolu disk, bozuk
  snapshot ve yarım yazım senaryoları).
- **İlk açılış dosyaları:** `/etc/rc` (açılış scripti), `/etc/motd` (karşılama
  yazısı), `/home/`, `/home/readme.txt`.
- **Aşama 9 kararları** (ayrıntı: `docs/TERMFS.md`): Inode = `{tür u16, ayrılmış u16, boyut
  u32, blok[12] u16}`. Boş klasör girdisi `ad[0] == 0` ile işaretlenir (inode 0 kök olduğu
  için 0 "boş" anlamına gelemez). Dosyada delik yok: sonun ötesine yazınca aradaki bloklar
  ayrılıp sıfırlanır. Hard link yok. `rename` hedef varsa `-E_EXIST` döner (üzerine yazmaz);
  açık dosya silinmez (`-E_BUSY`). `/dev` ve `/proc` TermFS'te boş klasörlerdir, devfs ve
  procfs üstlerine mount edilir; mount noktaları silinemez/taşınamaz. `readdir` `.` ve `..`
  girdilerini göstermez. `termfs_check()` (fsck) tutarlılığı denetler; testler her adımda
  çağırır. Kartta bütün dosya sistemi çağrıları tek kilit (`fs_lock`) içinde çalışır
  (aygıt dosyalarında okuma/yazma hariç). Görüntü bu aşamada her açılışta formatlanır.
- **Aşama 10 kararları** (ayrıntı: `docs/TERMFS.md` bölüm 5): mantık `fs/snapshot.c`
  (taşınabilir, sahte flash ile sınanır), kart tarafı `fs/persist.c`, sürücü
  `drivers/flash.S`. CRC yalnızca görüntüyü kapsar; CRC son kayıtla aynıysa yazılmaz.
  Açılışta CRC'si tutan kayıt ayrıca `termfs_check()`'ten geçer. Silinen bloklar
  sıfırlanır (oluştur + sil görüntüyü bayt bayt eski haline getirir). Ayrı durum
  satırı olmadığı için "syncing..." yerine sağ üst köşede `[SYNC]` + turuncu LED.
  Süre DWT çevrim sayacıyla ölçülür (`/proc/fs`); kayıt başına `uptime` ~1–2 s geri
  kalır. Otomatik kayıt ayrıcalıklı `sync` görevinde. `flash.S` sektör 10/11 dışını
  yazmaçlara dokunmadan reddeder. ktest flash'a yazmaz (yalnızca korumaları sınar).

#### 2.3.5 Bellek bütçesi
| Bölge | Kullanım |
|---|---|
| CCM 64 KB | TermFS görüntüsü 48 KB + 16 KB görev yığınları |
| SRAM 128 KB | çekirdek verisi, TCB'ler, fd tabloları, sabit bloklu ayırıcı (32 KB), editör tamponu (8 KB), tty tamponları |

CCM'ye DMA erişemez; bu projede DMA kullanılmadığı için sorun değil.
`malloc` yok; dinamik ihtiyaçlar sabit bloklu ayırıcıdan (`kmem_alloc`) karşılanır.

#### 2.3.6 Shell
- İstem: `termos:/home$ `. Satır düzenleme ve 8 komutluk geçmiş.
- Komut tablosu yapısı (ad, açıklama, fonksiyon) ile kolay genişleme.
- Komutlar: `help, clear, ls, cd, pwd, cat, echo, mkdir, rm, mv, touch, edit, cube, snake,
  sync, df, ps, top, uptime, free, led, accel, color, panic, reboot`.
- Yönlendirme: `echo merhaba > a.txt`, `>>` ekleme.
- Scriptler: `sh dosya.sh` satır satır çalıştırır, `#` yorum satırıdır.
  Açılışta `/etc/rc` otomatik çalışır. Derlenmiş program yükleme **yok** (kapsam dışı).
- **Aşama 11 kararları** (ayrıntı: `docs/SHELL.md`): shell (`apps/shell.c`) ve satır
  düzenleyici (`apps/lineedit.c`) yalnızca sistem çağrılarını kullanır ve `make test`
  ile PC'de sınanır (çağrılar gerçek VFS + TermFS + konsolla sağlanır). Shell tty'yi ham
  kipte kullanır (oklar ve geçmiş için); satır tek ekran satırında yatay kayar.
  Yönlendirme her komutta çalışır ve shell içinde yapılır (`dup2` çağrısı yok); dosyaya
  giden çıktıya renk kodu yazılmaz. Satırda en fazla 8 sözcük, 127 karakter; çift tırnak
  var. Betikler en fazla 3 düzey iç içe, hatalı satır betiği durdurmaz. Ek komut:
  `ls -l`. Shell `/home`'da başlar; `cd` tek başına `/home`'a gider. Henüz yazılmayanlar
  tabloda "henüz yazılmadı" der: `accel`. (`cube` Aşama 14'te yazıldı; o da betikten ve yönlendirmeyle çalışmaz.) (`top`, `panic`, `reboot` Aşama 13'te
  yazıldı: `apps/top.c` saniyede bir `/proc/tasks` okuyup %CPU gösterir; üçü de `edit` gibi
  betikten ve yönlendirmeyle çalışmaz; `reboot` önce `sync` yapar, `panic` yapmaz.) `ktest` shell komutu **olmadı**: çekirdek içi çalıştığı için açılışta
  otomatik çalışmayı sürdürür. `apps/demo.c` silindi.
- **`snake` (Aşama 15 eki; `apps/snake.c`, `tests/test_snake.c`):** metin modunda, yalnızca
  sistem çağrılarıyla. Alan 38 x 26 hücre, hücre = 2 sütun (ekranda kare); hücreler yazı
  rengi = arka plan rengi olacak şekilde basılır. Zamanlama `sys_poll` ile: adım 150 ms,
  her yemde 3 ms kısalır, en az 60 ms. Tuşlar: oklar ya da `wasd`, `p` duraklat, `r`
  (oyun bitince) yeniden, `q` / Esc / Ctrl+C çıkış. Kuyruğun o adımda boşalttığı hücreye
  girilebilir. `edit` gibi betikten ve yönlendirmeyle çalışmaz. Skor kaydedilmez.

#### 2.3.7 Metin editörü (`edit`)
- nano benzeri, tam ekran, ham tty modu. Üstte dosya adı ve "değişti" işareti,
  altta kısayol satırı.
- Tampon: satır dizisi veya gap buffer; en fazla 6 KB (TermFS dosya sınırı).
- Tuşlar: oklar, Home/End, Backspace, Delete, Enter, **Ctrl+S** kaydet,
  **Ctrl+Q** çık (kaydedilmemişse sor). Ekran kaydırma (dosya 28 satırdan uzunsa).
- Kaydet = dosyayı O_TRUNC ile yaz; kalıcılık için sonraki sync beklenir.
- **Aşama 12 kararları** (ayrıntı: `docs/EDIT.md`): `apps/edit.c` yalnızca sistem
  çağrılarını kullanır, `make test` ile PC'de sınanır (`tests/test_edit.c`; ortak düzenek
  `tests/host_env.h`). Tampon düz dizidir (6144 bayt, statik); satırlar taranarak bulunur.
  Ekran: 1 başlık + 28 metin + 1 kısayol/ileti satırı; uzun satırda bütün görüntü 20'şer
  sütun yatay kayar. Ek tuşlar: PgUp/PgDn, Tab (4'ün katına boşluk). Kaydederken sona
  `\n` eklenir. Ctrl+Q sorusu: `e` / `h` / `Esc`. Gösterilemeyen baytlar `.` görünür.
  `edit` betikten ve yönlendirmeyle çalışmaz. Bilinen sınır: disk doluyken kayıt yarım
  kalabilir (O_TRUNC eski içeriği siler; metin tamponda durur). Geri alma ve arama yok.

## 3. SPI komut protokolü (STM32 = master)

Her komut: `[opcode][argümanlar...]`. NSS bir komutun tamamı boyunca düşük kalır.

| Opcode | Ad | Argümanlar | Açıklama |
|---|---|---|---|
| 0x00 | NOP | – | Tuş okur: aynı baytta MISO'dan FIFO'nun başı gelir (boşsa 0x00) ve FIFO bir ilerler |
| 0x01 | PUTC_AT | x, y, ch, attr | Tek hücreye yaz |
| 0x02 | WRITE | x, y, attr, len, ch[len] | Satıra ardışık yaz (len ≤ 80) |
| 0x03 | CLEAR | attr | Tüm ekranı boşluk + attr ile doldur |
| 0x04 | SCROLL | n | n satır yukarı kaydır (donanımsal ofset), yeni satırları temizle |
| 0x05 | CURSOR | x, y, mode | mode: 0 gizli, 1 sabit, 2 yanıp sönen |
| 0x06 | FILL_RECT | x, y, w, h, ch, attr | Dikdörtgen doldur (pencereler, oyun) |
| 0x07 | STATUS | – | Cevap **bir sonraki baytta** MISO'dan gelir: bit 7 = meşgul, bit 6–0 = 0x54. Yani boşta 0x54, doldurma sürerken 0xD4. Master iki bayt gönderir (0x07, 0x00) ve ikincide okur. |
| 0x10 | GFX_MODE | mode | 0 metin, 1 grafik, 2 grafik + metin bindirme |
| 0x11 | GFX_CLEAR | color | Arka tamponu temizle |
| 0x12 | LINE | x0, y0, x1, y1, color | Arka tampona çizgi |
| 0x13 | TRI | x0, y0, x1, y1, x2, y2, color | Arka tampona dolu üçgen |
| 0x14 | SWAP | – | Sonraki vsync'te tamponları değiştir |
| 0x15 | GFX_STATUS | – | Cevap **bir sonraki baytta** (STATUS gibi): bit0 komut FIFO'su yarıdan fazla dolu, bit1 SWAP bekliyor, bit2 rasterizer meşgul (çiziyor ya da FIFO'da komut var). Boşta 0x00. Tuş tüketmez. |

Grafik koordinatları 0–159 / 0–119 arasındadır. Dışarı taşan çizimler kırpılır
(clipping), hata vermez (koordinat baytı 255'e kadar olabilir). Grafik komutları
(0x11–0x14) komut FIFO'suna girer; metin komutları ve GFX_MODE anında işlenir.

Grafik komutlarının ayrıntıları (Aşama 14'te kesinleşti; `cmd_decoder_tb`, `gfx_raster_tb`,
`gfx_top_tb` ile sınanır):

- **FIFO:** Bir grafik komutu ancak son baytı gelince rasterizer'a görünür. NSS komutun
  ortasında yükselirse ya da FIFO dolarsa komut **tümüyle atılır** (hata bildirilmez).
  Master, GFX_STATUS bit0 = 0 iken en fazla 128 bayt gönderirse FIFO taşmaz.
- **SWAP:** Rasterizer, SWAP'a gelince bir sonraki vsync'e kadar bekler; arkasındaki
  komutlar o ana kadar işlenmez (yoksa görünen tampona çizilirdi).
- **GFX_MODE:** mode > 2 yok sayılır. Renk argümanlarının yalnızca alt 4 biti kullanılır.
- **TRI:** top-left doldurma kuralı; köşe sırası önemsiz; alanı 0 ise hiçbir şey çizilmez.
  **LINE:** iki uç da çizilir.

Metin komutlarının ayrıntıları (Aşama 3'te kesinleşti, `cmd_decoder_tb` ile sınanır):

- **Cevap zamanlaması:** SPI'da cevap, sorunun gönderildiği baytta değil bir
  sonrakinde gelir. STATUS cevabı dışındaki her baytta MISO tuş FIFO'sunun başını taşır.
- **Tuş tüketimi (Aşama 6'da değişti):** FIFO yalnızca şu durumda ilerler: master'ın
  gönderdiği bayt bir NOP opcode'u ise **ve** o baytta gerçekten bir tuş gönderilmişse.
  Diğer komutların baytları sırasında MISO'da görünen tuş FIFO'da kalır. (İlk tasarımda
  her bayt bir tuş tüketiyordu; uzun bir WRITE sırasında tuşlar kaybolurdu.)
- **Meşgul:** CLEAR, SCROLL ve FILL_RECT saat çevrimi başına 1 hücre yazar (tam
  ekran 2400 çevrim = 48 µs). Bu sırada STATUS'un meşgul biti 1'dir ve gelen yeni
  CLEAR / SCROLL / FILL_RECT **yok sayılır**. STM32 sürücüsü bu üç komuttan
  sonra meşgul biti inene kadar STATUS sorgular. PUTC_AT ve WRITE meşgulken de
  yazılır ama doldurma üzerlerine yazabilir; sürücü yine beklemelidir.
- **Geçersiz argüman:** x ≥ 80 ya da y ≥ 30 ise komut yok sayılır (argümanları ve
  WRITE verisi yine de tüketilir). WRITE satır sonunda, FILL_RECT ekran
  sınırında kırpılır; bir alt satıra taşmaz. CURSOR'da mode > 2 yok sayılır.
- **CLEAR** scroll ofsetini sıfırlar ve rengini "dolgu rengi" olarak saklar.
  **SCROLL n** yeni açılan alt n satırı bu renkle ve boşlukla temizler; n ≥ 30
  tüm ekranı temizler, n = 0 hiçbir şey yapmaz.
- **Çerçeve:** Bir NSS çerçevesinde art arda birden fazla komut gönderilebilir.
  NSS yükselirse yarım kalan komut iptal olur (WRITE'ta o ana kadar yazılan
  hücreler kalır). Bilinmeyen opcode gelirse NSS yükselene kadar her şey yutulur.

Tuş okuma: STM32, KEY_IRQ yüksekken tek baytlık NOP çerçeveleri göndererek FIFO'yu
boşaltır (0x00 gelene kadar).
Değişiklik gerekirse önce bu tabloyu güncelle, sonra iki tarafı birlikte değiştir.

## 4. Donanım bağlantısı

| Sinyal | STM32 pini | FPGA pini |
|---|---|---|
| NSS (GPIO) | PB12 | PIN_43 (J4 üst sıra, baskıda "P43") |
| SPI2_MOSI | PB15 | PIN_46 (J4 "P46") |
| SPI2_SCK | PB13 | PIN_50 (J4 "P50") |
| GND | GND | J4'te P50 ile P51 arasındaki "GND" (**mutlaka ortak**) |
| SPI2_MISO | PB14 | PIN_51 (J4 "P51") |
| KEY_IRQ | PB11 (EXTI) | PIN_53 (J4 "P53") |

FPGA pinleri J4 başlığının üst sırasında yan yana durur (seçim: 2026-11-25).
SPI hatları (NSS, SCK, MOSI, MISO) Aşama 4'te donanımda doğrulandı (5,25 MHz); KEY_IRQ Aşama 6'da denenecek. J4'ün 3,3 V pinleri
STM32'ye **bağlanmaz** (iki kart kendi beslemesini kullanır, yalnızca GND ortaktır).

- SPI1 (PA5/6/7) kart üstü ivmeölçere bağlı olduğu için GPU'ya **SPI2** kullanılır.
  PB11–PB15 Discovery kartta boş (UM1472 Rev 3 tablo 5; PB10 mikrofon saati, kullanılmaz).
- İki taraf 3.3 V LVTTL. Kısa kablo kullan, ilk testlerde SCK'yi düşük tut (≈1 MHz),
  sonra 5.25 MHz'e (APB1 42 MHz / 8) çıkar.

### ⚠️ Pin kuralı
**FPGA pin numaralarını ASLA tahmin etme veya uydurma.** A-C4E6'nın pinleri
**kartın üstündeki baskıdan** okunur (`docs/img/board_top.jpg`) ve
`docs/PIN_CHECKLIST.md`'de kaynağı ve donanım doğrulama durumuyla tutulur
(SPI pinleri Aşama 3'te J4 başlığından seçilecek). Başka bir belgeden pin
alınacaksa önce o belgenin **bu karta** ait olduğu kart üstü baskıyla
karşılaştırılarak doğrulanır: ilk denemede benzer adlı başka bir kartın şeması
kullanıldı ve pinlerin neredeyse tamamı yanlış çıktı. Kartta reset butonu yok;
`rst_n` = K4 "DEV-CLR" (PIN_87). K1 "nCONFIG" FPGA'yı konfigürasyon flash'ından yeniden yükler (2026-12-02'den beri flash'ta TermOS tasarımı var; `make program` ile geçici yüklenmiş farklı bir tasarım varsa silinir), reset değildir. Bilinmeyen pinleri `fpga/quartus/pins.tcl` içinde `TODO` bırak ve
kullanıcıdan iste. Yanlış pin
kartı bozabilir. Aynı kural STM32 için de geçerli: kullanılan her pinin kartta
başka bir bileşene bağlı olmadığını kontrol et ve kontrol ettiğini belirt.

## 5. Klasör yapısı

```
fpga/           Makefile: `make sim` (testbench'ler), `make build` (Quartus + pin kontrolü), `make program` (JTAG, geçici), `make flash` (konfigürasyon flash'ına kalıcı yazar: EPCS16, `.jic` ile JTAG üzerinden)
fpga/rtl/       Verilog-2001 kaynakları (bir modül = bir dosya)
fpga/sim/       testbench'ler (*_tb.v) ve ortak monitör modeli (vga_checker.v), Icarus Verilog ile çalışır
fpga/quartus/   project.tcl (projeyi kurar; .qpf/.qsf üretilir, repoya girmez), pins.tcl, .sdc, font8x16.hex, bootscreen.hex (`make gen` ile üretilir)
stm32/          Makefile, linker script, startup
stm32/src/      kernel/ drivers/ (assembly, .S) · tty/ vfs/ fs/ lib/ apps/ (C)
stm32/include/  kernel_layout.h, stm32f407_regs.inc, assembly fonksiyonlarının C prototipleri
stm32/tests/    PC'de gcc ile çalışan birim testleri (TermFS, snapshot, VFS, ANSI ayrıştırıcı, satır disiplini, shell, editör, top, cube ve /dev/gfx, snake ve ekran koruyucu)
tools/          yardımcı scriptler (termkey.py: PC'den tuş gönderme, demo_play.py: sunum gösterimini termkey yolundan kendiliğinden oynatır, tfsdump.c: karttan indirilen TermFS görüntüsünü PC'de inceleme, check_pins.py, font2hex.py, make_bootscreen.py, ppm2png.py), fonts/ (font kaynağı ve lisansı)
README.md       proje özeti, kurulum, doğrulama durumu
docs/           mimari, DEMO.md, AI_REPORT.md, TOOLCHAIN.md, PIN_CHECKLIST.md, KERNEL.md, VFS.md, TERMFS.md, SHELL.md, EDIT.md, PANIC.md, GFX.md, PROMPT_LOG.md, prompt_log_raw.md, demo notları
.claude/        hook ayarı (prompt günlüğü otomasyonu)
```

## 6. Kodlama kuralları

- **Verilog:** Verilog-2001, senkron tasarım, tek saat (`clk_50m`), aktif düşük
  `rst_n`. `always @(*)` içinde latch oluşturma. Parametreler `localparam`/`parameter`.
  Modül başına testbench yaz; testbench kendini kontrol etsin (PASS/FAIL yazdırsın).
- **C:** C11, `-Wall -Wextra -Werror`, dinamik bellek (`malloc`) yok. Register
  erişimi CMSIS isimleriyle. Kesme içinde uzun iş yapma.
- **Assembly:** `.syntax unified`, `.thumb`, `.S` uzantısı (C ön işlemcisinden geçer).
  - AAPCS'e uy: R0–R3 argüman/dönüş, R4–R11 korunur, yığın 8 bayt hizalı.
  - Her fonksiyonun başında yorum bloğu: ne yapar, girdiler, çıktılar, bozduğu
    yazmaçlar, kesmeye karşı güvenli mi.
  - C ile paylaşılan sabitler ve yapı ofsetleri (TCB alanları, syscall numaraları,
    hata kodları) **tek bir başlıkta** (`include/kernel_layout.h`) `#define` olarak
    tanımlanır; hem C hem `.S` bunu include eder. C yapıları için `_Static_assert`
    ile `offsetof` kontrolü yapılır ki ofsetler kaymasın.
  - Atomik işlemler için `LDREX/STREX` veya kısa kritik bölgelerde `CPSID/CPSIE`.
  - Sihirli sayı yok; `.equ` ile adlandır.
  - Assembly modülleri PC'de test edilemediği için çekirdekte bir **`ktest`
    öz-test komutu** bulunur (zamanlayıcı, sleep, mutex, semafor, kuyruk, ayırıcı);
    sonuçları PASS/FAIL olarak ekrana yazar.
- Tanımlayıcılar İngilizce, yorumlar Türkçe olabilir.
- Her aşama derlenebilir ve test edilebilir halde bitmeli.

## 7. Çalışma biçimi (Claude Code için)

1. Her aşamada **önce plan çıkar**, kullanıcı onaylayınca kodla.
2. Doğrulayabildiğini doğrula: Verilog → Icarus simülasyonu, C → derleme,
   donanımdan bağımsız C modülleri (TermFS, tty, VFS yol çözümleme) → `stm32/tests/`
   altında PC'de birim testi (`make test`).
3. Kullanıcı işletim sistemi ve dosya sistemi konularında yeni öğreniyor.
   Yeni bir kavram içeren aşamada (SVC, VFS, inode, snapshot) kodlamadan önce
   kavramı kısaca ve örnekle açıkla.
4. **Donanımda çalıştığını iddia etme.** Monitörü ve kartı göremezsin. Donanım
   sonucu için kullanıcıya neyi kontrol edeceğini (ne görmeli, hangi LED yanmalı)
   açıkça yaz ve sonucu kullanıcıdan iste.
5. Emin olmadığın bir şeyi (pin, register, zamanlama) "doğrulanmadı" diye işaretle.

## 8. Prompt günlüğü (ZORUNLU)

İki katmanlı günlük tutulur:

1. **Ham kayıt — `docs/prompt_log_raw.md`:** Kullanıcının her prompt'u
   `.claude/hooks/log_prompt.py` hook'u ile **otomatik** eklenir. Bu dosyayı
   elle düzenleme. (Tek istisna, 2026-12-03: depo herkese açık yayımlanmadan önce #093'teki
   kişisel numara kullanıcının onayıyla `[numara]` yapıldı; PROMPT_LOG [027].)
2. **Açıklamalı günlük — `docs/PROMPT_LOG.md`:** Bunu **sen** tutarsın.
   Her anlamlı görevin (bir aşama, bir hata ayıklama, bir tasarım kararı)
   sonunda, cevabını bitirmeden önce şablona uygun bir kayıt ekle:

```markdown
## [NNN] YYYY-AA-GG — Aşama X: <kısa başlık>
- **Prompt:** <kullanıcının isteğinin 1-2 cümlelik özeti> (ham kayıt: #<no>)
- **Amaç:** <bu adım neyi çözüyordu>
- **YZ'nin yaptığı:** <oluşturulan/değişen dosyalar, önemli kararlar>
- **Doğrulama:** <simülasyon/derleme sonucu; donanım için "kullanıcı onayı bekliyor" veya kullanıcının bildirdiği sonuç>
- **Hatalar ve düzeltmeler:** <YZ'nin yanlış yaptığı veya eksik bıraktığı şeyler ve nasıl düzeltildiği; yoksa "yok">
- **Prompt dersi:** <prompt'un iyi/kötü yanı; bir dahakine nasıl daha iyi yazılırdı>
- **Durum:** ✅ tamam / ⚠️ kısmi / ❌ başarısız
```

Kurallar:
- Sonuçları **dürüst** yaz. Başarısız denemeler ve YZ hataları da kaydedilir;
  ödevin değeri burada.
- Kullanıcı daha sonra donanım sonucunu bildirirse ilgili kaydın Doğrulama ve
  Durum alanlarını güncelle.
- Basit sorular ("şu dosya nerede?") için kayıt açma; ham kayıt yeterli.

## 9. Yol haritası

| Aşama | İçerik | Bitti sayılması için |
|---|---|---|
| 0 | Repo, araç zinciri, pin şablonu | Araçlar kurulu, `pins.tcl` TODO'lu |
| 1 | VGA renk çubukları | Sim PASS + monitörde çubuklar |
| 2 | Metin modu (sabit yazı) | Monitörde okunur yazı |
| 3 | SPI slave + komut çözücü | Testbench PASS |
| 4 | STM32 bare-metal + GPU sürücüsü | STM32 ekrana yazı basıyor |
| 5 | Çekirdek (görevler, sleep, senkronizasyon) | 3 görev aynı anda ekranı güncelliyor |
| 6 | PS/2 klavye uçtan uca | Tuşa basınca ekranda harf |
| 7 | SVC sistem çağrıları + tty/konsol (ANSI) | Ayrıcalıksız görev `sys_write` ile renkli yazı basıyor |
| 8 | VFS + devfs + procfs | `cat /proc/tasks`, `echo on > /dev/led_green` (geçici test komutuyla) |
| 9 | TermFS (RAM) + PC birim testleri | `make test` PASS |
| 10 | TermFS flash snapshot | Reset sonrası dosyalar duruyor |
| 11 | Shell (dosya komutları, yönlendirme, scriptler, /etc/rc) | `ls`, `cat`, `echo >`, `sh` çalışıyor |
| 12 | Metin editörü `edit` | Dosya açıp düzenleyip kaydetme, reset sonrası duruyor |
| 13 | GPU ekstraları + panik ekranı + `top` | Yanıp sönen imleç, panik ekranı |
| 14 | Grafik modu + rasterizer (FPGA) ve `cube` (STM32) | Monitörde renkli, dönen dolu küp |
| 15 | Demo + dokümantasyon (+ opsiyonel snake, ekran koruyucu) | README, DEMO.md, AI_REPORT.md |

Zaman daralırsa sırayla atlanabilecekler: snake → ekran koruyucu → `top` →
MPU koruması → ANSI'nin renk dışı kısımları → `cube`'ün dolu üçgen kısmı
(tel kafes küp yine yapılır). **Atlanmaması gerekenler:** SVC, VFS, TermFS, editör.

Depolar (2026-12-03, herkese açık): `github.com/yusuferdogan/termOS` (bu deponun tamamı, `origin`) ve `github.com/yusuferdogan/fpga-gpu` (`fpga/` + gereken `tools/` ve belgelerin kendi başına derlenen tek commit'lik kopyası; RTL değişirse elle yeniden kopyalanır). Kişisel bilgi (numara vb.) depoya girmez.

Güncel aşama: **15 tamam: yol haritası bitti** (Aşama 15: `README.md`, `docs/DEMO.md`, `docs/AI_REPORT.md`; ek olarak `snake` ve ekran koruyucu: `make test` 9 takım PASS, test_snake 1235 kontrol, kartta ktest 17/17, shell yığını 736/2048, kullanıcı ikisini de monitörde doğruladı 2026-12-02; gösterim akışı baştan sona tek seferde prova edilmedi. Açık kalanlar: Aşama 6'nın gerçek PS/2 klavyeli denemesi. FPGA tasarımı 2026-12-02'de `make flash` ile konfigürasyon flash'ına yazıldı (silme, yazma, CRC doğrulaması başarılı; fabrika demosu silindi); güç kesilip açılınca TermOS ekranının kendiliğinden geldiğini kullanıcı monitörde doğruladı. RTL değişince kalıcı olması için yine `make flash` gerekir. Aşama 14: grafik modu, rasterizer, `cube`; `make sim` 11 testbench PASS, `make test` 8 takım PASS (test_cube 161 kontrol), Quartus 29/46 M9K; kartta ktest 17/17; kullanıcı monitörde dönen dolu küpü, tel kafesi ve tuşları doğruladı, 59 FPS, 2026-12-02; kenarlarda basamaklanma bilinen sınır. Aşama 13: panik ekranı, `top`, `reboot`; `make test` PASS, test_top 124 kontrol; kartta ktest 16/16, `panic` sonrası `k_panic_text` ST-LINK ile okundu (neden, görev, PC doğru), `reboot` sonrası dosya duruyor 2026-12-02; kullanıcı monitörde doğruladı. Aşama 12: editör; `make test` PASS, test_edit 209 kontrol; kartta `termkey --send` ile yazılıp kaydedilen dosya reset sonrası flash'tan doğru geldi 2026-12-02; kullanıcı monitörde doğruladı. Aşama 11: shell; `make test` PASS, test_shell 372 kontrol; kartta ktest 15/15, komutlar/betikler/yönlendirme/geçmiş ST-LINK ile dosya sistemindeki etkilerinden doğrulandı 2026-12-02; kullanıcı monitörde doğruladı. Aşama 10: flash snapshot; `make test` PASS, test_snapshot 2722 kontrol; kartta ktest 15/15, kayıt ~1,2 s; reset sonrası dosyaların durduğunu kullanıcı monitörde doğruladı 2026-12-02. Kullanıcının ilk denemesinde bir dosya kayboldu, yeniden üretilemedi, nedeni bilinmiyor (PROMPT_LOG [017]). Aşama 9: kartta ktest 14/14 PASS, komutlar monitörde kullanıcı tarafından doğrulandı 2026-12-02. Aşama 8: kartta ktest 13/13 PASS, komutlar ve mavi LED kullanıcı tarafından doğrulandı 2026-12-02. Aşama 7: PC testleri PASS, kartta ktest 11/11 PASS, konsol monitörde doğrulandı 2026-12-02. Aşama 6: PS/2 klavye bulunamadığı için gerçek klavyeli deneme bekliyor, giriş şimdilik `tools/termkey.py` ile PC'den veriliyor. Aşama 1, 2, 4 ve 5 monitörde doğrulandı; Aşama 5'te kartta ktest 6/6 PASS; Aşama 3 testbench'lerle ve Aşama 4'te gerçek SPI ile tamam, 2026-11-25)
