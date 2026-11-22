# TermOS — Claude Code Prompt Seti

Kullanım: Her aşamada ilgili prompt'u Claude Code'a yapıştır. Prompt'lar kısa,
çünkü ayrıntılar `CLAUDE.md`'de (Claude Code onu her oturumda otomatik okur).
Önerilen akış:

1. Prompt'u **plan modunda** gönder (Shift+Tab ile plan modu), planı oku, gerekirse düzelt.
2. Onayla, kodu yazdır, simülasyonu/derlemeyi çalıştırt.
3. Donanımda dene, sonucu "Donanım sonucu bildirme" şablonuyla yaz.
4. Günlük kaydının eklendiğini kontrol et (`docs/PROMPT_LOG.md`).

Dil bölümü: çekirdek ve sürücüler assembly, üst katmanlar C, GPU Verilog (ayrıntı CLAUDE.md'de).
Her prompt aynı yapıyı kullanır: **Bağlam → Görev → Kısıtlar → Kabul kriterleri.**
Bu yapı ödev raporunda "prompt tasarımı" başlığı altında anlatılabilir.

---

## Aşama 0 — Kurulum

```text
CLAUDE.md'yi oku. Aşama 0'ı yapıyoruz.

Görev:
1. CLAUDE.md'deki "Klasör yapısı" bölümündeki yapıyı oluştur (boş klasörlere .gitkeep).
2. Bilgisayarımda şu araçların kurulu olup olmadığını kontrol et ve sürümlerini yaz:
   iverilog, vvp, arm-none-eabi-gcc, make, st-flash veya openocd, python.
   Eksik olanlar için işletim sistemime uygun kurulum komutunu öner, kendin kurma.
3. fpga/quartus/pins.tcl dosyasını oluştur: CLAUDE.md'deki tüm FPGA sinyalleri
   (clk_50m, rst_n, vga_hs, vga_vs, vga_r/g/b, ps2_clk, ps2_data, uart_rx,
   spi_sck, spi_mosi, spi_miso, spi_nss, key_irq) için PIN_TODO yazılı satırlar,
   3.3-V LVTTL standardı ve kullanılmayan pinleri tri-state yapan ayar.
4. Bana A-C4E6 şemasından hangi bilgileri bulmam gerektiğini kısa bir kontrol
   listesi olarak ver (pinler, VGA renk bit sayısı, seri portun RS232 mi USB-seri mi
   olduğu, reset butonunun aktif seviyesi).
5. git init yap ve .gitignore ekle (Quartus db/, output_files/, stm32 build/).

Kısıt: Hiçbir pin numarası uydurma.
Kabul: Klasörler hazır, araç raporu ve kontrol listesi verildi, günlük kaydı eklendi.
```

---

## Aşama 1 — VGA renk çubukları

```text
CLAUDE.md'yi oku. Aşama 1: VGA zamanlama ve test deseni.

Bağlam: pins.tcl'deki VGA, saat ve reset pinlerini doldurdum. Kanal başına renk
biti: <1 / 5-6-5 / ...> (şemadan buldum).

Görev:
1. fpga/rtl/vga_timing.v: CLAUDE.md FPGA tarafı tablosundaki zamanlama, 50 MHz'den pixel enable,
   çıkışlar: hsync, vsync, visible, x[9:0], y[9:0].
2. fpga/rtl/top.v: 8 dikey renk çubuğu + 4 piksellik beyaz çerçeve çizen üst modül,
   COLOR_BITS parametreli.
3. fpga/sim/vga_timing_tb.v: kendini kontrol eden testbench. Bir tam karede
   satır başına 800, kare başına 525 piksel saydığını, hsync darbesinin 96 ve
   vsync darbesinin 2 satır sürdüğünü kontrol edip PASS/FAIL yazdırsın.
4. Testbench'i iverilog ile çalıştır, sonucu göster.
5. Quartus proje dosyalarını (.qpf/.qsf) oluştur ya da Quartus'ta nasıl
   oluşturacağımı adım adım yaz; komut satırı derleme komutunu da ver.

Kabul: Testbench PASS. Monitörde ne görmem gerektiğini tarif et; donanım
sonucunu ben bildireceğim.
```

---

## Aşama 2 — Metin modu

```text
CLAUDE.md'yi oku. Aşama 2: Metin modu renderer.

Görev:
1. Açık lisanslı bir 8x16 bitmap font bul veya üret; lisansını docs/FONT_LICENSE.md'ye yaz.
   Fontu fpga/quartus/font8x16.mif dosyasına çeviren bir Python script yaz
   (tools/ klasörüne). Kutu çizme ve blok karakterleri bulunsun.
2. fpga/rtl/font_rom.v, text_ram.v (çift portlu, attr dahil veya ayrı attr_ram.v):
   Quartus'un M9K'ya çıkarabileceği şekilde yaz (inference kalıbına uy).
3. fpga/rtl/text_renderer.v: 80x30 hücre. RAM ve ROM okuma gecikmesini hesapla,
   hsync/vsync/visible sinyallerini de aynı sayıda çevrim geciktir. Gecikme
   hesabını yorum olarak yaz.
4. RAM'in başlangıç içeriği olarak ekranın ortasına renkli
   "TermOS v0.1 - FPGA GPU" yazısı ve kenarda kutu çerçevesi koy.
5. Testbench: belirli bir hücrenin piksel çıktısının font verisiyle eşleştiğini
   kontrol etsin.
6. Kaynak kullanım tahminini ver (LE, M9K) ve EP4CE10 sınırlarıyla karşılaştır.

Kabul: Testbench PASS, Quartus derleme hatasız. Donanım testini ben yapacağım.
```

---

## Aşama 3 — SPI slave ve komut çözücü

```text
CLAUDE.md'yi oku. Aşama 3: SPI slave ve komut çözücü (CLAUDE.md'deki SPI komut protokolü).

Görev:
1. fpga/rtl/spi_slave.v: mod 0, MSB önce, sinyaller 50 MHz ile 2 FF senkronize.
   Bayt alındığında rx_valid darbesi; her baytın başında MISO'ya tx_byte yüklensin.
2. fpga/rtl/cmd_decoder.v: tablodaki tüm opcode'lar. Durum makinesi olarak yaz,
   durum diyagramını yorum olarak ekle. NSS yükselirse yarım komutu iptal et.
   Geçersiz koordinatları (x≥80, y≥30) yok say.
3. SCROLL için donanımsal başlangıç satırı ofsetini text_renderer'a ekle.
4. Testbench: SPI master modeli yaz (görev/task olarak), her opcode'u gönder,
   RAM içeriğini kontrol et. SCK = 1 MHz ve 6 MHz ile iki kez çalıştır.
5. Aşama 2'deki sabit yazıyı koru (açılış ekranı olarak).

Kabul: Tüm opcode testleri PASS. Hangi senaryoları test ettiğini liste halinde yaz.
```

---

## Aşama 4 — STM32 bare-metal ve GPU sürücüsü

```text
CLAUDE.md'yi oku. Aşama 4: STM32 tarafının iskeleti ve ilk uçtan uca test.
Dil: bu aşamadaki açılış kodu, saat kurulumu ve sürücüler (gpio, spi2, gpu) ARM Thumb-2 assembly (.S) ile yazılır, CLAUDE.md'deki assembly kurallarına uy. main ve test kodu C olabilir. Önce include/stm32f407_regs.inc ve include/kernel_layout.h'yi kur.

Görev:
1. stm32/: Makefile, linker script (STM32F407VG: kod için FLASH 768 KB — sektör 10-11 TermFS'e ayrılmış —, 128 KB SRAM, 64 KB CCM ayrı bölge olarak),
   startup kodu (vektör tablosu), CMSIS başlıklarını nereden alacağımı veya
   nasıl ekleyeceğini açıkla. HAL kullanma.
2. Saat kurulumu: HSE 8 MHz → 168 MHz (flash wait state'leri dahil).
3. drivers/gpio, drivers/spi2 (master, mod 0, ilk etapta ~1 MHz), drivers/gpu:
   gpu_clear, gpu_putc_at, gpu_write, gpu_cursor, gpu_scroll, gpu_status.
   Ayrıca imleç takipli gpu_puts (satır sonu ve otomatik scroll yazılımda).
4. main: STATUS ile FPGA'yı kontrol et; cevap doğruysa yeşil LED, değilse kırmızı LED.
   Sonra ekrana bir karşılama yazısı ve saniyede bir artan sayaç bas.
5. Kullanılan her STM32 pininin Discovery kartta boş olduğunu UM1472'ye göre
   kontrol ettiğini belirt; emin olmadıklarını işaretle.
6. Bana bağlantı şemasını (hangi kablo nereye) tablo olarak ver.

Kabul: `make` hatasız ve uyarısız derleniyor, `make flash` komutu var.
Donanımda LED ve ekran sonucunu ben bildireceğim.
```

---

## Aşama 5 — Çekirdek

```text
CLAUDE.md'yi oku. Aşama 5: TermOS çekirdeği.
Dil: bu aşamadaki çekirdeğin tamamı ARM Thumb-2 assembly (.S) ile yazılır, CLAUDE.md'deki assembly kurallarına uy. Sonunda ktest öz-test komutunun ilk sürümünü ekle (sleep, mutex, semafor, kuyruk).

Görev:
1. kernel/: TCB yapısı, görev oluşturma, SysTick (1 kHz), PendSV ile bağlam değişimi
   (PendSV handler'ı assembly ile; FPU bağlamını EXC_RETURN'e göre sakla),
   öncelikli round-robin, os_sleep, os_yield, idle görevi (WFI).
2. Mutex (öncelik mirası gerekmez), sayan semafor, sabit boyutlu mesaj kuyruğu.
3. Yığın kanaryası ve görev başına yığın kullanım ölçümü (ps komutu için).
4. GPU sürücüsünü mutex ile koru.
5. Demo: 3 görev. Biri ekranın sol üstünde saat (uptime), biri LED yakıp söndürüyor,
   biri farklı satırlara dönen bir çubuk animasyonu çiziyor. Hepsi aynı anda çalışmalı.
6. Bağlam değişiminin nasıl çalıştığını (yığın çerçevesi, hangi yazmaçları donanım,
   hangilerini yazılım saklıyor) docs/KERNEL.md'de bir diyagramla anlat.
   Bu dokümanı sunumda kullanacağım.

Kabul: Derleme temiz. Kodun kritik kısımlarını (PendSV, ilk görev başlatma)
satır satır neden öyle yazıldığıyla birlikte açıkla. ktest'in ekranda ne
yazdırması gerektiğini söyle; donanım sonucunu ben bildireceğim.
```

---

## Aşama 6 — PS/2 klavye

```text
CLAUDE.md'yi oku. Aşama 6: PS/2 klavyeden ekrana uçtan uca giriş.
Dil: bu aşamadaki STM32 kbd sürücüsü (EXTI işleyicisi ve scancode çevirisi) ARM Thumb-2 assembly (.S) ile yazılır, CLAUDE.md'deki assembly kurallarına uy.

Görev:
1. fpga/rtl/ps2_rx.v: ps2_clk düşen kenarında örnekleme (filtrelenmiş/senkronize),
   start/parite/stop kontrolü, hatalı çerçeveyi at. Zaman aşımıyla yarım çerçeveyi sıfırla.
2. fpga/rtl/key_fifo.v (16 bayt) ve KEY_IRQ çıkışı; spi_slave'in MISO'su FIFO'dan beslensin.
3. (Opsiyonel) uart_rx.v: 115200 8N1; kartın seri portu RS232 seviyesindeyse
   sadece FPGA içinde kullan.
4. Testbench: PS/2 cihaz modeliyle 'A' (0x1C), break kodu (F0 1C) ve hatalı parite gönder.
5. STM32 drivers/kbd: EXTI kesmesi → NOP ile FIFO'yu boşalt → mesaj kuyruğu.
   Scancode set 2 çevirisi: harfler, rakamlar, Enter, Backspace, Shift, Caps Lock,
   ok tuşları (E0 önekli). ABD düzeni.
6. Demo görevi: basılan tuşları ekrana yazsın.

Kabul: Testbench PASS, STM32 derleme temiz.
```

---

## Aşama 7 — SVC sistem çağrıları ve tty/konsol

```text
CLAUDE.md'yi oku (özellikle 2.3.1 ve 2.3.2). Aşama 7.

Dil: bu aşamadaki SVC girişi, dağıtıcı ve görev başlatma ARM Thumb-2 assembly (.S) ile yazılır, CLAUDE.md'deki assembly kurallarına uy. tty ve syscall kütüphanesi C'dir.

Önce bana kısaca açıkla: ayrıcalıklı/ayrıcalıksız mod, MSP/PSP ve SVC ile çekirdeğe
giriş nasıl çalışıyor? Bir yığın çerçevesi diyagramı çiz. Sonra planı çıkar.

Görev:
1. Görevleri ayrıcalıksız thread modunda (PSP) başlat; çekirdek ve kesmeler ayrıcalıklı.
2. SVC handler (assembly giriş + C dağıtıcı): numarayı kaydedilmiş PC'den oku,
   R0–R3 argümanlarını al, dönüş değerini yığındaki R0'a yaz. CLAUDE.md'deki
   sistem çağrısı tablosunu kullan; henüz olmayan çağrılar -ENOSYS döndürsün.
3. stm32/src/lib/syscall.h/.c: kullanıcı tarafı sarmalayıcılar (inline asm).
4. tty/: kanonik ve ham mod satır disiplini, Ctrl+harf ve özel tuş eşlemesi,
   ANSI çıkış ayrıştırıcısı (CLAUDE.md'deki alt küme) → gpu sürücüsü.
5. ANSI ayrıştırıcıyı ve satır disiplinini donanımdan bağımsız yaz,
   stm32/tests/ altında PC'de birim testi ekle (`make test`).
6. Demo: ayrıcalıksız bir görev sys_write ile renkli ANSI yazı bassın,
   sys_read ile kanonik modda satır okuyup geri yazsın.
7. Ayrıcalıksız görev ayrıcalıklı bir register'a yazmaya çalışırsa ne olduğunu
   açıkla (panik ekranında göreceğiz).

Kabul: make ve make test temiz. Kritik assembly kısmını satır satır açıkla.
```

---

## Aşama 8 — VFS, devfs, procfs

```text
CLAUDE.md'yi oku (2.3.3). Aşama 8.

Önce kısaca açıkla: VFS nedir, mount tablosu, vnode ve dosya tanımlayıcısı (fd)
arasındaki ilişki nedir? Örnek: `cat /proc/tasks` çağrısı katmanlardan nasıl geçer?

Görev:
1. vfs/: vfs_ops arayüzü, mount tablosu (en uzun önek), görev başına 8 fd,
   yol çözümleme (mutlak/göreli, `.` ve `..`, çalışma dizini).
2. fs/devfs.c: led_green|orange|red|blue, accel, tty, null.
3. fs/procfs.c: tasks, uptime, meminfo, fs (fs için şimdilik "yok" yazsın).
4. Sistem çağrılarını (open, close, read, write, lseek, readdir, stat, chdir,
   getcwd) VFS'e bağla. fd 0/1/2 → /dev/tty.
5. TermFS henüz yok: "/" için geçici, boş, salt okunur bir kök FS koy.
6. Yol çözümleme için PC birim testleri ekle (`/a/./b/../c` gibi durumlar).
7. Geçici test görevi: /proc/tasks'ı okuyup yazdırsın, /dev/led_green'e "on" yazsın.

Kabul: make ve make test temiz.
```

---

## Aşama 9 — TermFS (RAM'de) ve birim testleri

```text
CLAUDE.md'yi oku (2.3.4). Aşama 9: kendi dosya sistemimiz TermFS, önce sadece RAM'de.

Ben dosya sistemlerini yeni öğreniyorum. Kod yazmadan önce:
- Süper blok, blok bitmap'i, inode ve klasör girdisi kavramlarını bu projedeki
  sayılarla (48 KB, 512 B blok, 64 inode) açıkla.
- "/home/readme.txt dosyasını oku" işleminin diskte adım adım hangi bloklara
  dokunduğunu bir örnekle göster.
- Bunları docs/TERMFS.md'ye diyagramlarla yaz (sunumda kullanacağım).
Sonra planı çıkar ve onayımı bekle.

Görev:
1. fs/termfs.c/.h: format, mount, lookup, create, mkdir, unlink (boş klasör),
   rename, read, write, truncate, readdir, stat. Blok erişimi bir arayüzden
   geçsin (RAM görüntüsü işaretçisi); donanıma doğrudan bağımlılık olmasın.
2. Hata kodları: ENOENT, EEXIST, ENOSPC, ENOTDIR, EISDIR, ENOTEMPTY, EFBIG
   (6 KB sınırı), ENAMETOOLONG.
3. VFS'e "/" olarak bağla; ilk açılışta varsayılan dosyaları oluştur
   (/etc/rc, /etc/motd, /home/readme.txt).
4. procfs'deki /proc/fs dosyasını doldur (dolu/boş blok ve inode sayısı).
5. stm32/tests/test_termfs.c: format, dosya oluştur/yaz/oku, 6 KB sınırı, disk
   dolması, iç içe klasörler, silme sonrası blokların geri kazanılması,
   rename, 64 inode'u tüketme. Ayrıca rastgele işlemler yapıp sonucu basit bir
   "referans model" ile karşılaştıran bir test (fuzz benzeri).
6. TermFS görüntüsünü dosyaya döküp içeriğini gösteren tools/termfs_dump.py yaz
   (hata ayıklama ve sunum için).

Kabul: make test tüm testleri PASS. Test listesini ve sonuçları göster.
```

---

## Aşama 10 — TermFS flash snapshot

```text
CLAUDE.md'yi oku (2.3.4 Kalıcılık). Aşama 10.
Dil: bu aşamadaki flash sürücüsü ARM Thumb-2 assembly (.S) ile yazılır, CLAUDE.md'deki assembly kurallarına uy. snapshot mantığı C'dir.

Önce açıkla: neden flash'a doğrudan dosya yazmıyoruz da tüm görüntüyü snapshot
olarak yazıyoruz? İki sektörlü (A/B) düzen ve "başlık en son yazılır" kuralı
elektrik kesintisinde bizi nasıl korur? docs/TERMFS.md'ye ekle.

Görev:
1. drivers/flash.c: kilit açma/kapama, sektör 10/11 silme, 32 bit yazma,
   hata bayrakları. Sadece sektör 10 ve 11'e izin ver; başka adres gelirse reddet.
2. Linker script'te FLASH uzunluğunun 768 KB olduğunu ve map dosyasında kodun
   bu sınırı aşmadığını kontrol eden bir Makefile adımı ekle.
3. fs/snapshot.c: başlık {"TSNP", sıra no, uzunluk, CRC32}, sync (eski sektörü sil →
   görüntüyü yaz → doğrula → başlığı yaz), açılışta en yeni geçerli snapshot'ı yükle,
   ikisi de geçersizse formatla.
4. Otomatik sync: kirli ve son sync'ten beri ≥ 30 sn ise. sync sırasında tty'nin
   en alt satırında "syncing..." göster. Sync süresini ölçüp /proc/fs'e yaz.
5. Flash erişimini soyutla; PC testinde flash'ı bir bellek dizisiyle taklit et.
   Testler: normal sync/yükleme, sıra numarası taşması, CRC bozuk, görüntü yazılmış
   ama başlık yazılmamış (yarım yazım), iki sektör de boş.

Kabul: make test PASS. Donanım testi için bana adım adım senaryo ver
(dosya oluştur → sync → reset → dosya duruyor mu? / sync sırasında reset).
```

---

## Aşama 11 — Shell

```text
CLAUDE.md'yi oku (2.3.6). Aşama 11: shell.

Görev:
1. apps/shell: istem "termos:<cwd>$ ", kanonik tty modu, 8 komutluk geçmiş
   (yukarı/aşağı ok; geçmiş için tty'nin ham moduna gerekirse kısa süre geç).
2. Komut tablosu (ad, açıklama, fonksiyon). Argümanları boşluklara göre ayır,
   çift tırnak desteği olsun.
3. Komutlar: help, clear, ls (-l: boyut ve tür), cd, pwd, cat, echo, mkdir, rm,
   mv, touch, edit (Aşama 12'de dolacak), sync, df, ps, uptime, free, led,
   accel, color, reboot. ps/df/free ilgili /proc dosyasını okuyarak çalışsın.
4. Yönlendirme: `>` ve `>>`.
5. `sh dosya`: scripti satır satır çalıştır, `#` yorum. Açılışta /etc/motd'yi
   yazdır ve /etc/rc'yi çalıştır.
6. Shell yalnızca sistem çağrılarını kullansın (çekirdek fonksiyonlarını doğrudan
   çağırmasın); bunu kontrol eden bir derleme kuralı veya include düzeni kur.

Kabul: Derleme temiz. Her komut için örnek oturum çıktısı ver ki ekranda karşılaştırayım.
```

---

## Aşama 12 — Metin editörü

```text
CLAUDE.md'yi oku (2.3.7). Aşama 12: `edit` metin editörü.

Görev:
1. apps/edit: ham tty modu, ANSI ile tam ekran çizim. Üst satır: dosya adı ve
   değişti işareti (*). Alt satır: "^S Kaydet  ^Q Çık". Ortada 28 satırlık metin alanı.
2. Tampon yapısını seç (satır dizisi veya gap buffer), seçimini gerekçelendir.
   En fazla 6 KB; dolunca uyar.
3. Tuşlar: oklar, Home/End, Backspace, Delete, Enter, Ctrl+S, Ctrl+Q
   (kaydedilmemişse "Kaydedilsin mi? (e/h)").
4. Dikey kaydırma; 80 karakterden uzun satırlar için yatay kaydırma veya
   kesme — hangisini seçtiğini belirt.
5. Ekranı her tuşta baştan çizme; sadece değişen satırı yeniden çiz (SPI trafiğini
   azaltmak için). Gerekirse tty'ye yardımcı bir "satırı yaz" yolu ekle.
6. Tampon düzenleme mantığını donanımdan bağımsız yaz ve PC'de birim testi ekle.

Kabul: make ve make test temiz. Donanımda deneyeceğim senaryoyu yaz:
yeni dosya → yaz → kaydet → çık → cat → sync → reset → edit ile tekrar aç.
```

---

## Aşama 13 — GPU ekstraları, panik ekranı, top

```text
CLAUDE.md'yi oku. Aşama 13.
Dil: bu aşamadaki hata işleyicileri ve panik ekranı (GPU'ya doğrudan yazar) ARM Thumb-2 assembly (.S) ile yazılır, CLAUDE.md'deki assembly kurallarına uy. top uygulaması C'dir.

Görev:
1. FPGA: yanıp sönen donanımsal imleç (~2 Hz, vsync sayarak); FILL_RECT'in verimli
   çalıştığını testbench ile doğrula; SPI'yi 5.25 MHz'de tekrar test et.
2. HardFault/MemManage/BusFault/UsageFault: GPU'ya doğrudan (tty'yi atlayarak,
   çünkü sistem bozuk olabilir) mavi panik ekranı: "TermOS PANIC", hata türü,
   R0–R3, R12, LR, PC, xPSR, CFSR, hatalı görevin adı.
3. Shell'e `panic` komutu: ayrıcalıksız görevden çekirdek belleğine yazmaya çalışsın.
4. apps/top: /proc/tasks'ı her saniye okuyup tam ekran gösteren uygulama, q ile çıkış.
5. (Opsiyonel) MPU: her görev yığınının sonuna 32 baytlık koruma bölgesi.

Kabul: Testbench PASS, derleme temiz.
```

---

## Aşama 14 — Grafik modu ve 3D küp

```text
CLAUDE.md'yi oku (2.1.1 ve SPI protokolündeki 0x10–0x15). Aşama 14: grafik modu,
donanım rasterizer'ı ve `cube` komutu.
Dil: bu aşamadaki STM32 gfx sürücüsü ARM Thumb-2 assembly (.S) ile yazılır, CLAUDE.md'deki assembly kurallarına uy. cube uygulaması ve 3D matematiği C'dir.

Önce bana kısaca açıkla: çift tamponlama ve vsync'te SWAP yırtılmayı nasıl önler?
Kenar fonksiyonlarıyla üçgen doldurma nasıl çalışır, top-left kuralı neden gerekli?
Arka yüz eleme neden küp için derinlik tamponunu gereksiz kılar?
Bunları docs/GPU.md'ye diyagramlarla yaz. Sonra planı çıkar, onayımı bekle.

Görev (FPGA, sadece Verilog-2001, hazır IP yok):
1. fpga/rtl/gfx_fb.v: 160x120x4 bit ön/arka tampon (M9K inference), SWAP'ı vsync'te uygula.
2. fpga/rtl/gfx_raster.v: CLEAR, LINE (Bresenham), TRI (sınır kutusu + artımlı
   kenar fonksiyonları, top-left kuralı), ekran dışı kırpma.
3. fpga/rtl/gfx_cmd_fifo.v (256 B) ve cmd_decoder'a 0x10–0x15 opcode'ları.
4. text_renderer ile birleştir: 4x4 büyütme, mod 0/1/2, metin bindirme.
5. Testbench'ler: bilinen bir üçgeni çizdirip arka tampon içeriğini Python'la
   üretilmiş referans görüntüyle karşılaştır. Kenar paylaşan iki üçgende boşluk/çakışma
   olmadığını kontrol et. Tamponu PPM resim dosyası olarak dök (sunumda gösteririm).
6. Quartus kaynak raporunu (LE, M9K) CLAUDE.md'deki bütçeyle karşılaştır.

Görev (STM32):
7. drivers/gfx + devfs'te /dev/gfx: paketleri FIFO taşmadan GFX_STATUS'a bakarak gönder.
8. apps/cube: 8 köşe, 12 üçgen, FPU ile döndürme + perspektif, arka yüz eleme,
   6 sabit yüz rengi, SWAP ile kare senkronu, metin bindirmede FPS.
   `cube -w` tel kafes, ok tuşları dönme hızı, `q` çıkış ve metin moduna dönüş.
9. 3D matematiğini (döndürme, izdüşüm, eleme) donanımdan bağımsız yaz; PC'de birim
   testi ve PC'de PPM çıktısı üreten küçük bir "yazılım rasterizer" ile görsel kontrol.

Kabul: Testbench'ler PASS, make ve make test temiz. Monitörde ne görmem gerektiğini
tarif et; FPS ve görüntü sonucunu ben bildireceğim.
```

---

## Aşama 15 — Demo ve dokümantasyon

```text
CLAUDE.md'yi oku. Aşama 15: son dokunuşlar.

Görev:
1. Açılış ekranı: ASCII logo, sürüm, bellek ve FS bilgisi, /etc/motd.
2. (Zaman kalırsa) apps/snake: ok tuşları, blok karakterler, skor; en yüksek skor
   /home/snake.hi dosyasına kaydedilsin (FS'i demoda göstermek için).
3. README.md: proje özeti, mimari diyagramı, katmanlar, donanım bağlantısı,
   derleme/yükleme adımları, komut listesi, sınırlamalar.
4. docs/DEMO.md: 3–5 dakikalık canlı demo senaryosu. Önerilen akış: açılış →
   ls/cat → edit ile dosya yaz → cat /proc/tasks → echo on > /dev/led_green →
   cube → sync → reset → dosya hâlâ orada → panic.
   (Zaman kalırsa) 60 sn boşta kalınca cube'ü başlatan ekran koruyucuyu ekle.
5. docs/PROMPT_LOG.md özet tablosunu güncelle; ardından "Ödev raporu için günlük
   özeti" şablonundaki işi yap.

Kabul: Her şey derleniyor, README'yi takip eden biri projeyi sıfırdan kurabilir.
```

---

## Tekrar kullanılan şablonlar

### Donanım sonucu bildirme

```text
Donanım sonucu (Aşama <X>): <ne gördüm: örn. "çubuklar çıktı ama ekran sağa kaymış",
"monitör 'sinyal yok' diyor">. Günlükteki ilgili kaydın Doğrulama ve Durum
alanlarını güncelle. Sorun varsa önce olası nedenleri olasılık sırasıyla listele,
sonra hangi ölçüm/denemeyle hangisini eleyeceğimizi söyle. Kod değiştirmeden önce bana sor.
```

### Hata ayıklama

```text
Sorun: <belirti>. Beklenen: <ne olmalıydı>. Gözlenen: <ne oldu>.
Denediklerim: <...>. Hata mesajı/çıktı:
<yapıştır>
Tahmin yürütmeden önce kodu oku. Kök nedeni bulmadan yama yapma.
Bulduğun nedeni ve düzeltmeyi günlüğe "Hatalar ve düzeltmeler" olarak yaz.
```

### Kod açıklatma (sunuma hazırlık)

```text
<dosya/modül> nasıl çalışıyor? Sınıf arkadaşlarıma 2 dakikada anlatabileceğim
seviyede, bir diyagramla açıkla. Kod yazma.
```

### Ödev raporu için günlük özeti

```text
docs/PROMPT_LOG.md ve docs/prompt_log_raw.md'yi oku. Ödev raporu için
docs/AI_REPORT.md yaz: (1) YZ'yi hangi işlerde kullandım, (2) en etkili prompt
teknikleri ve örnekleri, (3) YZ'nin hata yaptığı yerler ve nasıl yakaladım,
(4) insan doğrulaması gereken yerler (donanım, pinler), (5) istatistik:
toplam prompt sayısı, aşama başına prompt, başarılı/başarısız denemeler.
Olmayan bir şeyi uydurma; sadece günlükteki bilgiyi kullan.
```
