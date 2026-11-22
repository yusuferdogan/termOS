# A-C4E6 pin tablosu ve doğrulama durumu

Pin numaraları **tahmin edilmez**. Bu dosyadaki her değer kartın şemasından
okunmuştur; `fpga/quartus/pins.tcl` buradaki değerleri kullanır.

## Kaynaklar

| Belge | Ne | Not |
|---|---|---|
| `fpga/fpga-kit-cyclone-iv-ep4ce6-schema-pdf.pdf` | Kartın şeması (OurFPGA.com, 2016/12/9, tek sayfa, taranmış resim) | Şema **EP4CE6E22C8** için çizilmiş. Karttaki çip EP4CE10E22C8N; aynı 144 bacaklı paket. |
| `fpga/ep4ce10.xls` | Altera'nın EP4CE10 pin listesi (sürüm 1.2) | Kartı değil çipi anlatır. Şemadan okunan pinlerin işlevini doğrulamak için kullanıldı. |

İki belge de satıcıya/Altera'ya ait olduğu için repoya eklenmedi (`.gitignore`).

## Doğrulama durumu

- **Şemadan okundu:** aşağıdaki tabloların tamamı. Şema taranmış resim olduğu
  için YZ pin numaralarını görüntüden okudu (2026-11-22).
- **Çapraz kontrol:** her pinin işlevi `ep4ce10.xls` ile karşılaştırıldı
  (ör. `clk_50m` gerçekten bir saat girişine denk geliyor).
- **Quartus:** Aşama 1 tasarımı EP4CE10E22C8 için hatasız derlendi; `tools/check_pins.py`
  yerleştirilen 9 portun hepsini `pins.tcl`'deki bacakta buldu. nCEO ayarı ayrı
  bir denemeyle sınandı: ayar yokken Fitter PIN_101 için hata veriyor, varken geçiyor.
- ⚠️ **Şema bu kartla birebir aynı değil (2026-11-22):** kartta 8 haneli 7 segment
  gösterge ve "K1 / nConfig" etiketli bir buton var; şemada gösterge 4 haneli ve
  böyle bir buton yok. Aşağıdaki pinlerin her biri donanımda ayrı ayrı sınanana
  kadar "şemadan okundu" sayılır. **Donanımda çalıştığı görülenler:** `clk_50m` (23)
  ve `led` (84): LED 1 Hz yanıp söndü.
- **K1 / nConfig butonu:** FPGA'yı flash'tan yeniden yapılandırır; JTAG ile yüklenen
  tasarım silinir, fabrika demosu geri gelir. Reset butonu DEĞİLDİR.
- **Donanımda doğrulanmadı.** Şemanın bu kart revizyonuna ait olduğu ve YZ'nin
  rakamları doğru okuduğu, ilk kez Aşama 1'de (monitörde görüntü) sınanacak.
  Kullanıcının tablodaki pinleri şemayla bir kez gözden geçirmesi önerilir.

## 1. Kartın kendisi

- [x] FPGA çipi: `EP4CE10E22C8N` (kullanıcı çipten okudu)
- [x] Osilatör: 50 MHz (şema: "X 50MHz")
- [x] Güç: 5 V, USB ya da adaptör girişi, DPDT anahtarla seçiliyor. Kart üstü
      regülatörler 3,3 V / 2,5 V / 1,2 V üretiyor.
- [ ] Konfigürasyon flash çipi: şemada "EPCS4N EPCS16" yazıyor, yani ikisinden
      biri takılı. Çipin üstündeki yazı: `__________`
      (yalnızca tasarımı flash'a kalıcı yazarken gerekir)

## 2. Aşama 1 pinleri (VGA renk çubukları)

| Sinyal | Şemadaki ad | FPGA pini | Çip işlevi (xls) | Not |
|---|---|---|---|---|
| `clk_50m` | FPGA_CLK | 23 | CLK1 (saat girişi) | 33 Ω seri direnç |
| `rst_n` | RESET | 25 | CLK3 (yalnızca giriş) | **Basılı = 0.** 10K pull-up + 100 nF |
| `vga_hs` | VGA_HSYNC | 101 | G/Ç, çift amaçlı: nCEO | 33 Ω seri. Quartus'ta "nCEO: use as regular I/O" ayarı gerekir (`pins.tcl`'de var) |
| `vga_vs` | VGA_VSYNC | 103 | G/Ç, çift amaçlı: CLKUSR | 33 Ω seri |
| `vga_r` | VGA_R | 106 | G/Ç | 1K seri |
| `vga_g` | VGA_G | 105 | G/Ç | 1K seri |
| `vga_b` | VGA_B | 104 | G/Ç | 1K seri |
| `buzzer` | BEEP | 110 | G/Ç | **0 = ses, 1 = sessiz** (PNP 8550, 10K pull-up) |
| `led` | LED1 | 84 | G/Ç | **0 = yanar** (470 Ω). Kalp atışı, 1 Hz |

- [x] VGA renk derinliği: **kanal başına 1 bit** → 8 renk, `COLOR_BITS = 1`.
- [x] Buzzer: pasif hoparlör, PNP transistörle sürülüyor; şemada jumper yok.
      Pull-up sayesinde FPGA boşken sessiz; açılıştaki ses, flash'taki demonun
      BEEP'i sürmesinden (tahmin, doğrulanmadı).
- ⚠️ **Parlaklık (doğrulanmadı):** R/G/B hatlarındaki seri direnç şemada 1K
  okunuyor. Monitörün 75 Ω sonlandırmasıyla bu yaklaşık 0,23 V eder (tam
  parlaklık 0,7 V). Görüntü soluk çıkabilir; Aşama 1'de monitörde görülecek.

## 3. Aşama 6 pinleri (klavye, seri port)

| Sinyal | Şemadaki ad | FPGA pini | Çip işlevi (xls) | Not |
|---|---|---|---|---|
| `ps2_clk` | PS_CLOCK | 119 | G/Ç (VREFB7N0) | 470 Ω seri, **5 V'a** 10K pull-up |
| `ps2_data` | PS_DATA | 120 | G/Ç | 470 Ω seri, **5 V'a** 10K pull-up |
| `uart_rx` | UART_RXD | 115 | G/Ç (RDN4) | MAX3232 R1OUT |
| (kullanılmıyor) | UART_TXD | 114 | G/Ç (RUP4) | MAX3232 T1IN |

- [x] Seri port: **RS232** (MAX3232 + DB9). STM32'ye doğrudan bağlanmaz.
- ⚠️ **PS/2 ve 5 V (Aşama 6'dan önce değerlendirilecek):** Cyclone IV pinleri
  5 V toleranslı değil. Kart, hatları 5 V'a 10K ile çekip FPGA'ya 470 Ω
  üzerinden veriyor; akım dirençlerle sınırlı. Kartın kendi tasarımı bu, ama
  klavye takılıyken hat geriliminin ölçülmesi iyi olur.

## 4. STM32 bağlantısı (SPI + KEY_IRQ) — henüz seçilmedi

Kartta **tamamen boş** genişleme pini yok denecek kadar az; başlıklardaki her
pin kart üstü bir bileşenle paylaşımlı:

| Başlık | FPGA pinleri | Paylaşıldığı bileşen |
|---|---|---|
| P2 (22x2) | 28–83 arası 38 pin | Hepsi **SDRAM** (veri, adres, kontrol) |
| P1 (19x2) | 110–137 | Buzzer, I2C, UART, PS/2, 7 segment gösterge |
| P1 (19x2) | 138, 141–144, 1, 2, 3, 7, 10, 11 | **LCD soketi** (LCD1–LCD11) |
| P1 (19x2) | 111 | Etiketsiz, başka yere gitmiyor görünüyor |
| P1 (19x2) | 24 | Etiketsiz; CLK2, yalnızca giriş |
| P3 (10x2) | 84–106 | LED'ler, butonlar, I2C, IR, VGA |

**Aday: LCD soketi pinleri.** LCD hatları yalnızca sokete gidiyor, üzerlerinde
pull-up ya da başka bileşen yok. Sokete LCD takılı değilse bu pinler serbest ve
P1 başlığında yan yana duruyor. 138 (çift amaçlı: DATA6) hariç tutulur.

P1 başlığındaki konumları (şemadaki çizimden okundu, **kart üstü baskıyla
doğrulanacak**):

| P1 pini | FPGA pini | Şemadaki ad | | P1 pini | FPGA pini | Şemadaki ad |
|---|---|---|---|---|---|---|
| 1 | GND | | | 2 | GND | |
| 23 | 138 | LCD2 | | 24 | 141 | LCD1 |
| 25 | 142 | LCD4 | | 26 | 143 | LCD3 |
| 27 | 144 | LCD6 | | 28 | 1 | LCD5 |
| 29 | 2 | LCD8 | | 30 | 3 | LCD7 |
| 31 | 7 | LCD10 | | 32 | 10 | LCD9 |
| 33 | 11 | LCD11 | | 34 | 24 | (etiketsiz) |
| 35 | 3,3 V | | | 36 | 3,3 V | |
| 37 | 5 V | | | 38 | 5 V | |

Seçim Aşama 3'te, kullanıcı onayıyla yapılacak. Önce doğrulanacaklar:

- [ ] LCD soketine modül takılı değil
- [ ] P1 başlığının pin 1 konumu ve yukarıdaki sıralama kart üstü baskıyla uyuşuyor
- [ ] STM32–FPGA kablosu için GND: P1 pin 1 veya 2

⚠️ **Asla bağlanmayacak pinler:** P1 37/38 ve P2 1/2 **5 V** taşıyor. STM32
pinlerine 5 V verilmemeli.

## 5. Kartta olup bu projede kullanılmayanlar

Yanlışlıkla sürülmemeleri için `pins.tcl` kullanılmayan pinleri giriş +
tri-state yapar. Hata ayıklamada işe yarayabilecekler:

| Bileşen | FPGA pinleri | Not |
|---|---|---|
| LED2–LED4 (LED1 kalp atışı olarak kullanılıyor) | 85, 86, 87 | **0 = yanar** (anot 3,3 V'ta, 470 Ω). 86/87 çift amaçlı (DEV_OE, DEV_CLRn) |
| KEY1–KEY4 | 88, 89, 90, 91 | **Basılı = 0**, 10K pull-up. Saat giriş pinleri (yalnızca giriş). DIP anahtarla aynı hatta: DIP "ON" ise tuş sürekli basılı görünür |
| SDRAM | 28–83 arası | Kullanılmıyor |
| 7 segment | 121–137 arası | Kullanılmıyor |
| I2C (AT24C08, LM75) | 98/99 ve 112/113 | Kullanılmıyor |
| IR alıcı | 100 | Kullanılmıyor |
