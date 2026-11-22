# Prompt Günlüğü — TermOS

Bu günlük, projenin yapay zekâ (Claude Code) ile nasıl geliştirildiğini kaydeder.
Her kayıt bir görevi; kullanılan prompt'u, YZ'nin ürettiğini, nasıl doğrulandığını
ve YZ'nin yaptığı hataları içerir. Prompt'ların kelimesi kelimesine hali
`prompt_log_raw.md` dosyasındadır (otomatik kayıt).

**Kullanılan araçlar:** Claude (mimari ve prompt tasarımı, claude.ai), Claude Code (kodlama).

## Özet tablo

| No | Aşama | Konu | Durum |
|---|---|---|---|
| 000 | – | Mimari ve prompt seti hazırlandı (claude.ai) | ✅ |
| 001 | – | OS tasarım kararları: TermFS, VFS, SVC, tty, editör (claude.ai) | ✅ |
| 002 | – | Dil bölümü (assembly/C/Verilog) ve 3D küp grafik modu (claude.ai) | ✅ |
| 003 | 0 (ön hazırlık) | Araç kurulumu kontrolü ve ham kayıt hook'unda Türkçe karakter hatası | ✅ |
| 004 | 0 | Repo iskeleti, `pins.tcl` şablonu, şema kontrol listesi, git | ✅ |
| 005 | 1 (hazırlık) | Kart şemasından pinlerin okunması | ⚠️ |

---

## [000] 2026-11-17 — Hazırlık: mimari ve prompt seti
- **Prompt:** Elimdeki STM32F407 Discovery ve Cyclone IV FPGA kartıyla, FPGA'da küçük bir GPU, STM32'de mini bir OS yapıp VGA monitörde terminal gibi sunmak istiyorum; mimariyi ve Claude Code için prompt'ları çıkar, prompt günlüğü de tutulsun.
- **Amaç:** Kodlamaya başlamadan önce mimariyi, protokolü ve aşamalı prompt setini netleştirmek.
- **YZ'nin yaptığı:** `CLAUDE.md` (mimari + kurallar), `docs/PROMPTS.md` (aşama prompt'ları), bu günlük ve otomatik ham kayıt hook'u.
- **Doğrulama:** Mimari, FPGA kaynak sınırına göre kontrol edildi (tam renkli framebuffer sığmıyor, bu yüzden metin modu seçildi). FPGA pinleri doğrulanamadı, kullanıcı şemadan dolduracak.
- **Hatalar ve düzeltmeler:** İlk taslakta YZ, istenmeden doğrudan Verilog kodu yazdı. Kullanıcı kodun Claude Code ile yazılacağını belirtince yaklaşım "mimari + prompt seti" olarak değiştirildi.
- **Prompt dersi:** Hedefi ve rolleri en başta söylemek (hangi aracın ne yapacağı) gereksiz çıktıyı önler.
- **Durum:** ✅

## [001] 2026-11-18 — Tasarım: işletim sistemi ve dosya sistemi kararları
- **Prompt:** "İşletim sisteminin nasıl olacağını, hangi dosya sistemini kullanacağımızı hiç tartışmadık." Ardından kullanıcı seçenekler arasından kararlarını verdi.
- **Amaç:** İlk mimaride eksik kalan OS tasarımını (depolama, dosya sistemi, ayrıcalık modeli, konsol) netleştirmek.
- **YZ'nin yaptığı:** Seçenekleri karşılaştırdı: depolama için RAM / dahili flash / microSD, dosya sistemi için kendi FS / FatFs / littlefs. Önerileri sundu ve üç karar sorusu sordu. Kullanıcının kararlarına göre `CLAUDE.md`'ye "2.3 TermOS işletim sistemi tasarımı" bölümünü ekledi (SVC tablosu, tty/ANSI, VFS + devfs + procfs, TermFS yerleşimi, bellek bütçesi, shell, editör). Yol haritasını 10 aşamadan 15 aşamaya çıkardı, `PROMPTS.md`'ye 7–14. aşamaların prompt'larını yazdı.
- **Kullanıcının kararları:** Depolama için STM32'nin kendi flash'ı. Dosya sistemi olarak kendi FS'imiz (TermFS; kullanıcı bu konuda yeni olduğu için prompt'lara "önce kavramı açıkla" adımı eklendi). VFS ve metin editörü olacak. Derlenmiş program çalıştırma kapsam dışı, onun yerine scriptler. Sistem çağrıları SVC ile, konsol ANSI tabanlı tty üzerinden.
- **Doğrulama:** Sayılar tutarlılık için kontrol edildi. TermFS 96 bloğu 48 KB ediyor. Inode 32 bayt ve 12 doğrudan blok içeriyor, bu da en fazla 6 KB'lık dosya demek. Kod alanı sektör 0–9'u kapsıyor (768 KB). Sektör silme süresi ve donma etkisi donanımda ölçülecek.
- **Hatalar ve düzeltmeler:** YZ ilk mimaride OS tasarımını atlayıp doğrudan prompt'lara geçmişti. Eksikliği kullanıcı fark etti.
- **Prompt dersi:** Ürün tasarımında YZ "nasıl"a (kod, prompt) hızla geçebiliyor. "Neyi" (gereksinimler, tasarım kararları) önce tartışmasını açıkça istemek gerekiyor. Seçenekleri tablo halinde isteyip kararı insanın vermesi iyi çalıştı.
- **Durum:** ✅

## [002] 2026-11-18 — Tasarım: dil bölümü ve 3D küp grafik modu
- **Prompt:** "OS assembly ile, GPU Verilog ile yazılacak; dokümana ekle. GPU yetersiz demiştin, ama renkli ekranda dönen 3D bir küp (ekran koruyucu ya da shell komutu olarak) yapılabilir mi?"
- **Amaç:** Dil kararlarını sabitlemek ve GPU'nun sınırları içinde bir 3D gösteri tasarlamak.
- **YZ'nin yaptığı:** Tam OS'u assembly ile yazmanın maliyetini (süre, hata ayıklama, PC'de test yapılamaması) belirtip kapsamı sordu. Kullanıcı "çekirdek ve sürücüler assembly, üst katmanlar C" seçeneğini seçti. YZ, `CLAUDE.md`'ye dil bölümünü ve assembly kodlama kurallarını ekledi: AAPCS, C ile ortak `kernel_layout.h`, `.equ` register dosyası, assembly testi için `ktest` öz-test komutu. GPU için Verilog-2001 ve "hazır IP yok" kuralı eklendi. Küp için 160x120x4 bit çift tamponlu grafik modu tasarlandı: donanım rasterizer'ı (CLEAR, LINE, TRI, vsync'te SWAP), komut FIFO'su, SPI opcode'ları 0x10–0x15 ve `/dev/gfx`. İş bölümü şöyle: STM32 köşe dönüşümü, FPGA rasterleştirme. Yol haritasına Aşama 14 (grafik + cube) eklendi, demo aşaması 15 oldu.
- **Doğrulama:** FPGA bellek bütçesi tahmin edildi (yaklaşık 29/46 M9K). Gerçek değer Quartus raporuyla doğrulanacak. Küpün 6 yüzü 8 renkli palete sığıyor.
- **Hatalar ve düzeltmeler:** Daha önceki "GPU yetersiz" ifadesi fazla genellemeydi. Sığmayan şey tam çözünürlüklü framebuffer'dı; düşük çözünürlüklü grafik modu sığıyor.
- **Prompt dersi:** "Assembly ile yazılacak" gibi kısa bir talep birkaç farklı kapsamla yorumlanabiliyor. YZ'nin maliyeti açıklayıp seçenek sunması yanlış yönde büyük bir iş yapılmasını önledi.
- **Durum:** ✅

## [003] 2026-11-18 — Aşama 0 (ön hazırlık): araç kurulumu kontrolü ve hook düzeltmesi
- **Prompt:** Kullanıcı önce klasördeki dosyaları okuttu, sonra Aşama 0'dan önce hangi araçları kurması gerektiğini sordu, kurulumdan sonra da kontrol etmemi istedi. (ham kayıt: #001; önceki iki prompt hook yüklenmediği için kayıtlı değil)
- **Amaç:** Aşama 0'a başlamadan araç zincirinin hazır olduğunu görmek ve prompt günlüğünün gerçekten çalıştığından emin olmak.
- **YZ'nin yaptığı:** Kurulu araçları taradı ve kurulum listesi verdi (MSYS2 üzerinden make, gcc, arm-none-eabi-gcc, iverilog, gtkwave, openocd; ayrıca Quartus Prime Lite). Kurulumdan sonra sürümleri okudu: GNU Make 4.4.1, gcc 16.2.0, arm-none-eabi-gcc 16.1.0 (Cortex-M4 hard-float kütüphanesi `thumb/v7e-m+fp/hard` mevcut), Icarus Verilog 13.0, OpenOCD 0.12.0 (`board/stm32f4discovery.cfg` mevcut), Quartus Prime 24.1std Lite (Cyclone IV E aygıt desteği kurulu), Python 3.12, Git. `.claude/hooks/log_prompt.py` dosyasında stdin'i UTF-8 olarak çözecek şekilde tek satır değiştirdi.
- **Doğrulama:** Sürümler komut çıktısından okundu. Hook düzeltmesi geçici bir klasörde Türkçe karakterli örnek girdiyle denendi, dosyaya doğru UTF-8 baytları yazıldı. ST-LINK ve USB-Blaster sürücüleri doğrulanamadı: kartlar takılı değildi, sürücü deposunda yalnızca `usbblasterii.inf` görünüyor, ST-LINK sürücüsü görünmüyor. Kullanıcı kartları takınca kontrol edilecek. **Güncelleme 2026-11-22 (ham kayıt: #002):** Kullanıcı sürücüleri kurdu. Sürücü deposunda `stlink_dbg_winusb.inf` (2.2.0.0) ve `usbblstr.inf` (2.12.28.0) var. "Altera USB-Blaster" takılı ve durumu OK; `jtagconfig` kabloyu görüyor ama "Unable to read device chain - JTAG chain broken" veriyor, yani FPGA'ya henüz ulaşılamadı. Discovery kartı (ST-LINK/V2-1, VID_0483/PID_374B) Windows tarafından daha önce "ST-Link Debug" olarak tanınmış, kontrol anında takılı değildi; OpenOCD ile bağlantı denenmedi. Tüm araçlar ve `quartus_sh` artık PATH'te. Hook düzeltmesi gerçek kayıtta da doğrulandı: #002 girdisinde Türkçe harfler doğru. **Güncelleme 2 (aynı gün):** "Chain broken" nedeni FPGA kartının enerjisiz olmasıydı. Kullanıcı güç verince `jtagconfig -n` zincirde tek aygıt gösterdi: kimlik `020F10DD` (EP4CE6/EP4CE10 ve 10CL006/10CL010 ailesinin ortak kimliği; hangisi olduğu çipin üstündeki yazıdan anlaşılır). Kullanıcı, güç verilince buzzer'ın öttüğünü bildirdi (flash'taki fabrika demosu olduğu tahmin ediliyor, doğrulanmadı); flash silinmedi, Aşama 1'de buzzer pini pasif seviyede tutulacak. **Güncelleme 3 (aynı gün, ham kayıt: #005):** Discovery kartı takıldı; OpenOCD 0.12.0 `board/stm32f4discovery.cfg` ile bağlandı: ST-LINK V2J38M27 (0483:374B), hedef gerilimi 2,89 V, Cortex-M4 r0p1, aygıt kimliği `0x10076413` (0x413 = STM32F405/407 ailesi), flash 1024 KiB. Yalnızca okuma yapıldı, flash'a yazılmadı.
- **Hatalar ve düzeltmeler:** (1) Hook, proje klasörü dışından açılan oturumlarda yüklenmedi; ilk iki prompt ham kayda girmedi. Oturum `terminal-os` içinden açılınca düzeldi. (2) Ham kayıttaki #001 girdisinde Türkçe harfler bozuk çıktı ("dediÄŸin"). Neden: Windows'ta Python `sys.stdin`'i cp1254 ile çözüyor, Claude Code ise UTF-8 gönderiyor. `sys.stdin.buffer.read().decode("utf-8")` ile düzeltildi. YZ hook dosyasını ilk okuduğunda bu riski fark etmedi, ancak ilk gerçek kayıt bozuk çıkınca gördü. #001 girdisi "elle düzenleme" kuralı gereği bozuk haliyle bırakıldı. (3) YZ'nin kurulum listesindeki PATH adımı uygulanmış olmasına rağmen, bu oturum PATH değişikliğinden önce açılan terminalden başladığı için araçlar PATH'te görünmedi; tam yol ile kontrol edildi.
- **Prompt dersi:** "Kontrol eder misin" gibi açık uçlu bir istek, YZ'nin yalnızca araç sürümlerine değil hook'un çıktısına da bakmasını sağladı. Otomasyonu (hook) kurduktan sonra ilk çıktısını gözle kontrol etmek gerekiyor; "hata vermedi" çalıştığı anlamına gelmiyor.
- **Durum:** ✅ tamam (araçlar, JTAG zinciri ve ST-LINK bağlantısı doğrulandı)

## [004] 2026-11-22 — Aşama 0: repo iskeleti, pin şablonu, kontrol listesi
- **Prompt:** "Şimdi ne yapalım" sorusuna YZ Aşama 0 planını sundu; kullanıcı "onaylıyorum başla" dedi ve A-C4E6'nın hangi kart olduğunu sordu. (ham kayıt: #006, #007)
- **Amaç:** Kod yazmaya başlamadan önce klasör yapısını, pin şablonunu ve sürüm kontrolünü hazırlamak; kullanıcının şemadan bulması gereken bilgileri netleştirmek.
- **YZ'nin yaptığı:** Eksik klasörleri `.gitkeep` ile oluşturdu (`stm32/src/{kernel,drivers,tty,vfs,fs,lib,apps}`, `stm32/include`, `stm32/tests`, `tools`). `fpga/quartus/pins.tcl` yazdı: 16 sinyal için `PIN_TODO`, 3.3-V LVTTL, kullanılmayan pinler giriş + tri-state; tek bir `PIN_TODO` kalmışsa hata verip duruyor. `docs/TOOLCHAIN.md` (sürümler, kurulum, kart bağlantı kontrolleri) ve `docs/PIN_CHECKLIST.md` (şemadan bulunacaklar) yazdı. `.gitignore` ekledi, `git init` ve ilk commit'i yaptı. `CLAUDE.md`'de üç küçük değişiklik: bölüm 7'nin madde numaraları sıraya kondu, katman diyagramındaki devfs satırına `gfx` eklendi, FPGA modül tablosuna `buzzer` çıkışı satırı eklendi; güncel aşama 1 yapıldı.
- **Doğrulama:** `pins.tcl`, geçici klasördeki deneme Quartus projesinde (EP4CE10E22C8) `quartus_sh -t` ile çalıştırıldı: 16 uyarı ve beklenen hatayla durdu; genel atamalar ve G/Ç standardı `.qsf` dosyasına yazıldı. Pin atama yolu yalnızca geçici kopyada sahte bir pinle denendi; gerçek dosyada hiçbir pin numarası yok. Donanımda hiçbir şey denenmedi.
- **Hatalar ve düzeltmeler:** `PROMPTS.md`'deki Aşama 0 sinyal listesinde buzzer yoktu; kart açılışta öttüğü için YZ plana ekledi ve kullanıcı onayladı. YZ ayrıca kart adındaki "C4E6"nın EP4CE6 olabileceğini fark etti (JTAG kimliği `020F10DD`, EP4CE6 ve EP4CE10'da ortak); `CLAUDE.md` EP4CE10 diyor. Bu doğrulanmadı, kontrol listesinin ilk maddesi yapıldı. EP4CE6 çıkarsa M9K sayısı 46 değil 30 olur ve grafik modunun bellek bütçesi yeniden hesaplanmalı. **Güncelleme (aynı gün, ham kayıt: #008):** Kullanıcı çipin üstündeki yazıyı okudu: `EP4CE10E22C8N`. `CLAUDE.md` doğruymuş, YZ'nin şüphesi boşa çıktı; bütçe değişmedi.
- **Prompt dersi:** Kullanıcı hazır Aşama 0 prompt'unu yapıştırmak yerine "şimdi ne yapalım" diye sordu; YZ planı kendi çıkardığı için oturumda öğrenilenler (buzzer, tek USB kablo, çip belirsizliği) plana girebildi. Hazır prompt setini körü körüne uygulamak yerine, o ana kadar öğrenilenlerle güncellemek daha iyi sonuç veriyor. Onay mesajına ayrı bir soru eklemek ("A-C4E6 nedir") sorun çıkarmadı ama terimin baştan açıklanmamış olması YZ'nin eksiği.
- **Durum:** ✅ tamam (Aşama 1 için şema bilgisi bekleniyor)

## [005] 2026-11-22 — Aşama 1 (hazırlık): kart şemasından pinlerin okunması
- **Prompt:** Kullanıcı önce `fpga/ep4ce10.xls` dosyasını koyup "aradığın böyle bir şey mi" diye sordu, ardından klasöre bir PDF koyduğunu söyledi. (ham kayıt: #009, #010)
- **Amaç:** Aşama 1 için gereken FPGA pinlerini (saat, reset, VGA, buzzer) ve sonraki aşamaların pinlerini tahmin etmeden, belgeden çıkarmak.
- **YZ'nin yaptığı:** `ep4ce10.xls`'in kartın değil çipin pin listesi (Altera) olduğunu açıkladı ve kullanıcıdan kart şemasını istedi. Gelen PDF kartın şemasıydı ama tek sayfalık taranmış resimdi (metin katmanı yok). YZ resmi PyMuPDF ile çıkarıp bölge bölge büyüterek okudu: saat 23, reset 25, VGA HS/VS/R/G/B 101/103/106/105/104, buzzer 110, PS/2 119/120, UART RX 115. VGA'nın kanal başına 1 bit, reset'in ve buzzer'ın aktif düşük, seri portun RS232 (MAX3232) olduğunu çıkardı. `pins.tcl` gerçek pinlerle güncellendi, `docs/PIN_CHECKLIST.md` kaynak ve doğrulama durumuyla yeniden yazıldı, `CLAUDE.md`'de renk paragrafı, buzzer satırı ve pin kuralı güncellendi. İki belge `.gitignore`'a eklendi.
- **Doğrulama:** Okunan her pinin işlevi Altera pin listesiyle karşılaştırıldı (saat pini CLK1'e, butonlar saat girişlerine denk geliyor; tutarlı). Atamalar geçici bir Quartus projesinde EP4CE10E22C8 için sentez + Fitter'dan hatasız geçti; pin raporu 11 sinyali beklenen bacaklarda gösterdi. **Donanımda doğrulanmadı**; şemanın bu kart revizyonuna ait olduğu ve rakamların doğru okunduğu Aşama 1'de monitörde sınanacak.
- **Hatalar ve düzeltmeler:** (1) `pdftoppm` kurulu olmadığı için PDF doğrudan okunamadı; YZ geçici klasöre PyMuPDF kurup resmi çıkardı. İlk kırpmalar ölçek hatası yüzünden %75 çözünürlükte çıktı, yakınlaştırma artırılarak düzeltildi. (2) Şema EP4CE6 için çizilmiş, kart EP4CE10; aynı paket olduğu için pinler aynı kabul edildi, bu bir varsayım. (3) Beklenmeyen bulgular: kartta gerçekten boş genişleme pini neredeyse yok (P2'nin tamamı SDRAM ile paylaşımlı), bu yüzden SPI pinleri seçilmedi, aday olarak LCD soketi pinleri önerildi; `vga_hs` çift amaçlı nCEO bacağında, Quartus ayarı eklendi; VGA renk dirençleri 1K okunuyor, görüntü soluk çıkabilir; PS/2 pull-up'ları 5 V'a bağlı. (4) `pins.tcl`'deki "tek TODO varsa dur" kuralı Aşama 1'i engelleyecekti; henüz kullanılmayan SPI sinyalleri için açık bir istisna listesi eklendi.
- **Prompt dersi:** "Aradığın böyle bir şey mi" diye sormak, yanlış belgeyle ilerlemeyi önledi. YZ'nin "şema" derken neyi kastettiğini (çip pin listesi değil, kart bağlantıları) baştan örnekle anlatması bir turu kazandırırdı. Taranmış belgeden okunan sayılar için YZ'ye "kaynağını ve doğrulama durumunu yaz" kuralı (CLAUDE.md'deki pin kuralı) işe yaradı: hangi bilginin okunmuş, hangisinin varsayım olduğu ayrı duruyor.
- **Durum:** ⚠️ kısmi (pinler okundu ve Quartus'tan geçti; donanım doğrulaması ve SPI pin seçimi bekliyor)
