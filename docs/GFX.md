# GFX.md — Grafik modu, rasterizer ve `cube` (Aşama 14)

## 1. Kavramlar (kısaca)

- **Framebuffer (kare tamponu):** Ekrandaki her pikselin rengini tutan bellek. Metin
  modunda bellek "hangi hücrede hangi harf var"ı tutuyordu; grafik modunda doğrudan
  pikselleri tutar. 640x480'lik tam bir tampon bu FPGA'ya sığmaz, bu yüzden tampon
  **160x120**'dir ve her pikseli ekranda 4x4'lük bir kare olarak gösterilir.
- **Çift tampon ve SWAP:** Tek tampon olsaydı monitör, çizim yarıdayken tamponu okur ve
  yarım kare gösterirdi (titreme, yırtılma). Bu yüzden iki tampon var: **ön** tampon
  ekranda gösterilir, **arka** tampona çizilir. Kare bitince `SWAP` ikisinin rolünü
  değiştirir. Değişim, ekranın alt kenarı çizildikten sonra (**vsync**) yapılır; monitör
  hiçbir zaman yarım kare görmez.
- **Rasterleştirme:** "Şu üç köşeli üçgeni çiz" isteğini "şu piksellerin rengi şu olsun"a
  çevirmek. Burada FPGA yapar, saat çevrimi başına 1 piksel.
  - *Çizgi (Bresenham):* Yalnızca toplama/çıkarma ile, her adımda "x'te mi y'de mi
    ilerleyeyim" kararını bir hata teriminin işaretine bakarak verir.
  - *Üçgen (kenar fonksiyonları):* Her kenar için `E(x, y) = A·(x − xa) + B·(y − ya)`
    değeri, noktanın kenarın hangi yanında olduğunu söyler. Üç kenarın üçünde de iç
    taraftaysa piksel üçgenin içindedir. `E` doğrusal olduğu için bir piksel sağa gidince
    `A`, bir satır aşağı inince `B` eklenir: **çarpma gerekmez**.
  - *Top-left kuralı:* İki üçgenin ortak kenarındaki pikseller iki üçgene de "kenarın tam
    üstünde" görünür. Kural, böyle bir pikseli yalnızca kenarı sol ya da üst kenar olan
    üçgene verir; böylece ne boşluk kalır ne de piksel iki kez boyanır.
- **İş bölümü:** Gerçek ekran kartlarındaki gibi. STM32 **köşe noktası işleme** yapar
  (8 köşeyi döndür, perspektifle ekrana izdüşür, arkaya bakan yüzleri ele); FPGA
  **rasterleştirir ve gösterir**.
- **Arka yüz eleme:** Küpün bir yüzü kameraya bakmıyorsa hiç çizilmez. Yüzün köşeleri
  dışarıdan bakınca hep aynı dönüş yönünde sıralıdır; izdüşümü alınmış üç köşenin 2B
  çapraz çarpımının işareti, yüzün öne mi arkaya mı baktığını verir. Küp dışbükey olduğu
  için görünen yüzler birbirini örtmez; derinlik tamponu gerekmez.

## 2. FPGA tarafı

```
 spi_slave ─► cmd_decoder ──(GFX_MODE: anında)──────────────────► gfx_mode
                  │ 0x11–0x14 baytları
                  ▼
              gfx_fifo (256 B, onaylı yazma) ─► gfx_raster ─► arka tampon ┐
                                                    │ front               │ gfx_ram ×2
 vga_timing ─ vsync başı ───────────────────────────┘                     │ (160x120)
      │ x, y ─► gfx_mixer ◄─ ön tampon ◄───────────────────────────────────┘
      └──────► text_renderer ─► (r, g, b, opaque) ─► gfx_mixer ─► çıkış kaydedicisi ─► VGA
```

| Modül | Görev |
|---|---|
| `gfx_ram` | Bir tampon: 19200 piksel × 4 bit, M9K çıkarımı. İki tane var. Bu kartta yalnızca alt 3 bit (R, G, B) gösterildiği için Quartus 4. biti belleğe koymuyor (tampon başına 8 M9K). |
| `gfx_fifo` | 256 baytlık komut FIFO'su. **Onaylı yazma:** bir komutun baytları, son bayt gelene kadar okuyucuya görünmez; komut yarıda kalırsa (NSS yükseldi) ya da FIFO dolarsa geri alınır. Rasterizer hiçbir zaman yarım komut görmez. |
| `gfx_raster` | FIFO'dan komut okur, arka tampona çizer (GFX_CLEAR, LINE, TRI), SWAP'ta vsync'i bekler. Üçgende köşeler hangi sırayla verilirse verilsin çizilir (alan işareti bulunur, gerekirse iki köşe yer değiştirir). Alanı 0 olan üçgen çizilmez. |
| `gfx_mixer` | Ön tamponu okur (adres = (y/4)·160 + x/4), metin katmanıyla birleştirir. Gecikmesi `text_renderer` ile aynıdır (3 çevrim), iki katman piksel piksel üst üste gelir. |

- **Modlar:** 0 metin, 1 grafik, 2 grafik + metin. Mod 2'de **boşluk olmayan** hücreler
  (ve imleç hücresi) arka plan renkleriyle birlikte grafiğin üstüne çizilir; boşluk
  hücreleri saydamdır. Mod komutu FIFO'ya girmez, anında uygulanır.
- **Renk:** piksel değerinin alt 3 biti = metin attr'siyle aynı sıra (bit 2 kırmızı,
  bit 1 yeşil, bit 0 mavi). `COLOR_BITS` parametresi korunur.
- **Kırpma:** koordinatlar 0–255 gelebilir; 160x120'nin dışındaki pikseller yazılmaz.
- **Süreler (50 MHz, saat başına 1 piksel):** GFX_CLEAR 19200 çevrim = 0,38 ms; üçgen =
  sınır kutusunun alanı + kurulum (en fazla ~1500 çevrim); tam ekran üçgen ~0,4 ms.
- **Kaynak kullanımı (Quartus raporu):** 2282 / 10320 mantık elemanı (%22), **29 / 46 M9K**
  (text_ram 7, font_rom 4, tuş FIFO'su 1, komut FIFO'su 1, grafik tamponları 2 × 8).
  Fmax 76 MHz (85 °C yavaş model), 50 MHz'de en kötü kurulum payı 6,9 ns.

### Testler (`make sim`)

- `gfx_raster_tb`: 742 senaryo, 8,8 milyon piksel yazması. Üçgenler çarpmayla
  hesaplanan bağımsız bir modelle piksel piksel karşılaştırılır (315 üçgen: iki yön,
  dejenere, kırpılan, ekran dışı, rastgele). Top-left kuralı ayrıca bağımsız denetlenir:
  iki üçgenden oluşan dikdörtgen tam olarak `[x0, x1) × [y0, y1)` olmalı ve her piksel
  **tam bir kez** yazılmalı; ortak kenarlı rastgele üçgen çiftlerinde çift/eksik piksel
  olmamalı. Çizgiler (312): uç noktalar, piksel sayısı, komşuluk, ideal doğrudan sapma
  ≤ yarım piksel. SWAP'ın vsync'i beklemesi, FIFO onay/iptal/dolu durumları.
- `cmd_decoder_tb` (senaryo 14): komut baytlarının FIFO'ya aynen girmesi, yarım komutun
  hiç girmemesi, GFX_STATUS cevabı ve tuş tüketmemesi, dolu FIFO'da komutun tümden
  atılması, metin ekranının etkilenmemesi.
- `gfx_top_tb`: uçtan uca. SPI pinlerinden komut, VGA pinlerinden 640x480 kare okunur
  ve beklenen görüntüyle karşılaştırılır: SWAP'tan önce hiçbir şey değişmez, mod 1,
  çift tampon, mod 2 bindirme, mod 0'a dönüş. Kare: `docs/img/stage14_gfx.png`.

## 3. STM32 tarafı

- **Sürücü `drivers/gfx.S` (assembly):** `gfx_send` (hazır baytları tek SPI çerçevesinde
  gönderir), `gfx_status`, panik için kilitsiz `gfx_mode_impl`. Metin sürücüsüyle aynı
  kilidi (`gpu_mutex`) kullanır.
- **`/dev/gfx` (`vfs/gfxdev.c`, taşınabilir):** Paket = SPI protokolündeki baytların aynısı.
  - `write`: bir ya da daha fazla **tam** komut (0x10–0x14). Önce tamamı denetlenir
    (bilinmeyen opcode, yarım komut, mod > 2 → `-E_INVAL`, hiçbir şey gönderilmez), sonra
    en fazla 120 baytlık parçalar halinde gönderilir; her parçadan önce FIFO'nun "yarıdan
    fazla dolu" biti beklenir (FIFO taşmaz).
  - `read`: çizim bitene **ve** bekleyen SWAP gerçekleşene kadar bekler, 1 durum baytı
    verir. SWAP'tan sonra okumak = "kare ekrana çıkana kadar bekle".
  - Aynı anda tek açılış (`-E_BUSY`); kapanınca metin moduna döner. FPGA 250 ms içinde
    hazır olmazsa `-E_IO`.
  - Açıkken ekran onu açan görevindir: başka görevlerin tty çıktısı çizilmez (atılır).
    Sahibi yazabilir (mod 2'deki başlık satırı böyle yazılır).
- **VFS:** `vfs_ops`'a isteğe bağlı `open` / `close` kancaları eklendi (aygıt açılışı
  reddedebilsin ve kapanışta toparlanabilsin diye).
- **`cube` (`apps/cube.c`, yalnızca sistem çağrıları):** FPU ile döndürme; `sin`/`cos`
  kendi polinomu (libm yok). Kamera uzaklığı 5, izdüşüm ölçeği 150: küp hangi açıda
  olursa olsun ekranın içinde kalır. Her kare tek `write` (GFX_CLEAR + görünen yüz
  başına 2 TRI + SWAP, en fazla 99 bayt), ardından `read` ile vsync beklenir.
  Tuşlar: oklar dönme hızı, `w` tel kafes, `q` / Esc / Ctrl+C çıkış. Üst satırda FPS.
  Kartta ölçülen: 59 FPS (bu VGA zamanlamasının kare hızı 25 MHz / (800 × 525) = 59,5 Hz).
- **Panik:** panik ekranı artık önce `GFX_MODE 0` gönderir.
- **ktest 17:** SWAP gönderir, FPGA'nın "SWAP bekliyor" demesini ve en geç 20 ms içinde
  gerçekleştirmesini bekler. FPGA'da eski tasarım yüklüyse FAIL verir.

### Testler (`make test`, `test_cube`: 161 kontrol)

sin/cos libm ile; izdüşüm bağımsız double hesabıyla (yarım piksel içinde); arka yüz
eleme 14 400 açıda bağımsız "normal kameraya bakıyor mu" hesabıyla; paket biçimi;
`/dev/gfx` kuralları (geçersiz paket, parçalama, dolu FIFO, zaman aşımı, tek açılış);
`cube_main`'in gönderdiği bayt dizisi (tuşlar, hız sınırı, tel kafes, FPS, hata yolu);
shell komutu. Sürücü sahtedir; FPGA'nın kendisi burada sınanmaz.

## 4. Bilinen sınırlar

- Kanal başına 1 bit: 8 renk, gölgelendirme yok.
- Köşe koordinatları tam sayıdır (160x120 ızgarası) ve her piksel 4x4 büyütülür: kenarlar
  basamaklıdır, küp dönerken 4 piksellik adımlarla kayar; neredeyse yandan görünen ince
  yüzler kesik şeritler halinde görünür. Kullanıcı bunu monitörde "biraz titreme" olarak
  gördü; videodan kare kare incelendi, yırtılma ya da kaybolan kare yok. Azaltmak için alt
  piksel hassasiyeti (16 bit sabit noktalı koordinat) gerekir; yapılmadı.
- Mod değişimi anında uygulanır (vsync beklemez): değiştiği karede bir kez yırtılma olabilir.
- Dolu FIFO'ya gelen komut sessizce atılır; `/dev/gfx` bunu önler ama SPI'ı doğrudan
  kullanan bir kod (yok) dikkat etmelidir.
- Ekran koruyucuya geçişte ilk karede (1/60 sn) tamponda kalan eski görüntü görünebilir.

## 5. Ekran koruyucu (Aşama 15 eki)

Shell, istemde tuş beklerken `sys_poll(0, 60000)` kullanır. Süre dolarsa `cube_saver()`
çağrılır: `/dev/gfx` açılır, **mod 1** (yalnızca grafik) seçilir, küp döner; ilk tuşta
(tuş okunup atılır) aygıt kapanır ve FPGA metin moduna döner.

Metin ekranını saklayıp geri yüklemek gerekmez: mod 1'de metin belleği gösterilmez ama
silinmez, ve koruyucu tty'ye tek bayt yazmaz. Bu yüzden uyanınca ekran, yarım yazılmış
komut satırı ve imleç dahil, bıraktığın gibidir. `/dev/gfx` açıkken başka görevlerin tty
çıktısı çizilmediği için koruyucu sırasında arka planda yazılan bir şey (ör. `[SYNC]`
işareti) görünmez.

Yalnızca shell isteminde çalışır; `edit`, `top`, `snake`, `cube` içinde devreye girmez.
Testler: `test_snake.c` içinde `test_saver` (gönderilen baytlar, tty'ye yazılmadığı, tuşun
yutulduğu, ekranın korunduğu, FPGA cevap vermezse shell'in sürdüğü).
