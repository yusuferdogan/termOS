# A-C4E6 pin tablosu ve doğrulama durumu

Pin numaraları **tahmin edilmez**. Bu dosyadaki her değerin kaynağı ve
donanımda sınanıp sınanmadığı yazılıdır; `fpga/quartus/pins.tcl` buradaki
değerleri kullanır.

## Kaynak

**Kartın üstündeki baskı.** A-C4E6 kartında pin tablosu doğrudan kartın üzerine
basılmış. Kullanıcının çektiği fotoğraf: `docs/img/board_top.jpg`. Tablolar
fotoğraf büyütülerek okundu (2026-11-22).

Çapraz kontrol: baskıdan okunan 86 pinin tamamı Altera'nın EP4CE10 pin
listesinde (`fpga/ep4ce10.xls`) G/Ç ya da saat girişi olarak geçiyor, tekrar
eden pin yok; butonlar K2/K3 ve "CLK-IN" etiketli başlık pinleri gerçekten saat
giriş bacaklarına denk geliyor.

### Kullanılmayan kaynak: yanlış şema

`fpga/fpga-kit-cyclone-iv-ep4ce6-schema-pdf.pdf` (OurFPGA.com) **bu kartın
şeması değil**; benzer adlı başka bir karta ait. İlk pin tablosu oradan okundu
ve saat pini dışında tamamı yanlış çıktı. Fark şöyle anlaşıldı: şemada 4 haneli
gösterge, RESET butonu ve SDRAM var; kartta 8 haneli gösterge, nCONFIG /
DEV-CLR / DEV-OE butonları var, SDRAM yok. O şemadaki hiçbir bilgi kullanılmıyor.

## Doğrulama durumu

| Durum | Anlamı |
|---|---|
| ✅ donanım | Kartta denendi, çalıştığı görüldü |
| 📋 baskı | Kart baskısından okundu, henüz denenmedi |

## 1. Kartın kendisi

- [x] FPGA çipi: `EP4CE10E22C8N` (kullanıcı çipten okudu; fotoğrafta da görünüyor)
- [x] Konfigürasyon flash'ı: baskıda "EPCS16 / M25P16" (U7)
- [x] Osilatör: 50 MHz (baskı: CLK_50M)
- [x] Güç: adaptör jakı ya da USB-B; regülatörler 3,3 V / 2,5 V / 1,2 V
- [x] SDRAM **yok** (yanlış şemanın aksine)

## 2. Butonlar

| Buton | Baskı | FPGA pini | Durum | Not |
|---|---|---|---|---|
| K1 | nCONFIG | (çipin nCONFIG bacağı) | ✅ donanım | **Reset değil.** FPGA'yı flash'tan yeniden yapılandırır; JTAG ile geçici yüklenen tasarım silinir, flash'taki tasarım gelir (2026-12-02'den beri TermOS; önce fabrika demosuydu) |
| K2 | P90 | 90 | 📋 baskı | Saat giriş pini (yalnızca giriş) |
| K3 | P91 | 91 | 📋 baskı | Saat giriş pini (yalnızca giriş) |
| K4 | DEV-CLR P87 | 87 | ✅ donanım | **Basılı = 0.** Projede `rst_n` olarak kullanılıyor |
| K5 | DEV-OE P86 | 86 | ✅ donanım | Basılı = 0. Projede `btn_test_n`: basılıyken renk çubukları gösterilir |

Kartta ayrı bir reset butonu yok.

## 3. Projede kullanılan pinler

| Sinyal | Baskı | FPGA pini | Çip işlevi (xls) | Durum | Not |
|---|---|---|---|---|---|
| `clk_50m` | CLK_50M P23 | 23 | CLK1 (saat girişi) | ✅ donanım | |
| `rst_n` | K4 DEV-CLR P87 | 87 | G/Ç, çift amaçlı: DEV_CLRn | ✅ donanım | Basılı = 0 |
| `led` | D8 P84 | 84 | G/Ç | ✅ donanım | **0 = yanar.** Kalp atışı, 1 Hz |
| `btn_test_n` | K5 DEV-OE P86 | 86 | G/Ç, çift amaçlı: DEV_OE | ✅ donanım | Basılı = 0 |
| `buzzer` | BELL P141 | 141 | G/Ç | ✅ donanım | 0 = en yüksek ses, 1 = en zayıf (ince) ses; **tam susmuyor** |
| `vga_hs` | VGA HS P142 | 142 | G/Ç | ✅ donanım | Monitörde doğru görüntü (2026-11-25) |
| `vga_vs` | VGA VS P143 | 143 | G/Ç | ✅ donanım | Monitörde doğru görüntü (2026-11-25) |
| `vga_r` | VGA R P2 | 2 | G/Ç | ✅ donanım | Monitörde doğru görüntü (2026-11-25) |
| `vga_g` | VGA G P1 | 1 | G/Ç | ✅ donanım | Monitörde doğru görüntü (2026-11-25) |
| `vga_b` | VGA B P144 | 144 | G/Ç | ✅ donanım | Monitörde doğru görüntü (2026-11-25) |
| `ps2_clk` | PS/2 SCK P11 | 11 | G/Ç | 📋 baskı | Aşama 6 |
| `ps2_data` | PS/2 DATA P10 | 10 | G/Ç | 📋 baskı | Aşama 6 |
| `uart_rx` | MAX232 RX P114 | 114 | G/Ç | 📋 baskı | Opsiyonel. "RX"in FPGA girişi olduğu varsayıldı, doğrulanmadı |

- [x] VGA renk derinliği: baskıda kanal başına tek pin → **1 bit**, 8 renk, `COLOR_BITS = 1`.
- [x] Seri port: RS232 (MAX232 + DB9). STM32'ye doğrudan bağlanmaz.
- [ ] **Buzzer FPGA'dan tamamen susturulamıyor** (pin 141 olduğu donanımda doğrulandı).
      Üç durumlu test (`diag3`, kullanıcı gözlemi): pin 0 sürülünce en yüksek ses,
      bırakılınca (boşta) orta, 1 sürülünce en zayıf ama hâlâ rahatsız edici ince ses.
      (Daha önceki iki durumlu testte kullanıcı tersini bildirmişti: "0'da ses
      azalıyor"; üç durumlu test daha ayrıntılı olduğu için o esas alındı.)
      Olası neden (**doğrulanmadı**, devre şeması yok): buzzer'ı süren transistör 5 V'tan
      besleniyor, FPGA pini ise en fazla 3,3 V verebiliyor; transistör hiçbir seviyede
      tam kapanmıyor. Ses pin seviyesine göre değiştiği için kısa devre belirtisi değil;
      fabrika demosu da aynı şekilde ötüyor.
      J1 jumper'ı buzzer'la ilgili değil (5V / LCD / 3.3V: LCD besleme seçimi).
      Tasarım pini 1'de tutuyor (`BUZZER_OFF = 1`). Kalan ses için donanım çözümü
      gerekiyor: buzzer'ın deliğini bantlamak (geri alınabilir) ya da buzzer'ı sökmek.
      2026-11-24: 0 seviyesi tekrar denendi, daha yüksek çıktı (1 = en zayıf, iki kez
      doğrulandı). 10 kat bant sesi yeterince kesmedi.
- [x] VGA: VGA→HDMI dönüştürücü üzerinden monitörde net ve parlak görüntü
      (`docs/img/stage2_monitor.jpg`). Dönüştürücünün USB gücü tam takılı olmalı;
      değilse ekran simsiyah kalıyor. Fotoğrafta beyaz hafif pembemsi; nedeni belirsiz.
- [ ] PS/2 hatlarının hangi gerilime çekildiği bilinmiyor (5 V olabilir; Aşama 6'dan önce ölçülecek).

## 4. STM32 bağlantısı (SPI + KEY_IRQ)

J4 başlığı (2 sıra) serbest pinleri dışarı veriyor. Baskıdaki sıra, soldan sağa:

| Üst sıra | 3.3V | P28 | P31 | P33 | P38 | GND | P43 | P46 | P50 | GND | P51 | P53 | P55 | GND | P88 |
|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|
| **Alt sıra** | 3.3V | P30 | P32 | P34 | P39 | GND | P42 | P44 | P49 | GND | P52 | P54 | P58 | GND | P89 |

- P88 ve P89'un yanında "CLK-IN" yazıyor: saat giriş pinleri, **yalnızca giriş**.
- P58 aynı zamanda 1 numaralı DIP anahtarına bağlı (baskıda DIP sırası P58…P68).
- Fotoğrafta başlıkta baskıdaki etiket sayısından bir sütun fazla pin var gibi
  görünüyor (en soldaki iki sütun 3,3 V olabilir). Kablolar takılırken pinler
  **baskıdaki adlarına göre** bulunur (sayarak değil).

Seçilen pinler (kullanıcı onayı, 2026-11-25): üst sıra, ortadaki GND'nin iki yanı.

| Sinyal | Yön (FPGA'ya göre) | FPGA pini | J4 baskısı | STM32 pini | Durum |
|---|---|---|---|---|---|
| `spi_nss` | giriş | 43 | P43 | PB12 | ✅ donanım (Aşama 4: STM32 ile STATUS ve yazma, 5,25 MHz) |
| `spi_mosi` | giriş | 46 | P46 | PB15 | ✅ donanım (Aşama 4: STM32 ile STATUS ve yazma, 5,25 MHz) |
| `spi_sck` | giriş | 50 | P50 | PB13 | ✅ donanım (Aşama 4: STM32 ile STATUS ve yazma, 5,25 MHz) |
| GND | – | – | P50 ile P51 arasındaki GND | GND | 📋 baskı |
| `spi_miso` | çıkış (NSS pasifken yüksek empedans) | 51 | P51 | PB14 | ✅ donanım (Aşama 4: STM32 ile STATUS ve yazma, 5,25 MHz) |
| `key_irq` | çıkış | 53 | P53 | PB11 | 📋 baskı |

- Üç girişte FPGA içi zayıf pull-up açık: STM32 bağlı değilken hatlar boşta
  kalıp rastgele komut üretmez (NSS = 1 pasif).
- ⚠️ J4'ün **3,3 V pinleri STM32'ye bağlanmaz.** Yalnızca 5 sinyal ve GND.
- STM32 tarafındaki pinlerin (PB11–PB15) Discovery kartta boş olduğu Aşama 4'te
  UM1472'den doğrulanacak.

## 5. Kartta olup bu projede kullanılmayanlar

Yanlışlıkla sürülmemeleri için `pins.tcl` kullanılmayan pinleri giriş +
tri-state yapar. Hepsi 📋 baskıdan okundu.

| Bileşen | FPGA pinleri |
|---|---|
| LED'ler D3–D7 | 72, 73, 74, 80, 83 |
| LED'ler D9–D14 | 77, 76, 75, 71, 70, 69 |
| 7 segment, segmentler A–H | 127, 126, 125, 124, 121, 120, 119, 115 |
| 7 segment, haneler BIT0–BIT7 | 128, 129, 132, 133, 135, 136, 137, 138 |
| LCD soketi D0–D7 | 101, 103, 104, 105, 106, 110, 111, 112 |
| LCD soketi RS / WR / EN | 85, 99, 100 |
| DIP anahtar 1–8 | 58, 59, 60, 64, 65, 66, 67, 68 |
| 24C04 EEPROM SDA / SCK | 3, 7 |
| MAX232 TX | 113 |
| CLK_USER | 24 |

## 6. Geçmiş: yanlış şemayla yüklenen ilk tasarım

İlk Aşama 1 yüklemesinde tasarım, yanlış şemadan gelen pinlerle 101, 103, 104,
105, 106 ve 110 numaralı bacakları sürdü. Bu kartta bunlar LCD soketinin D0–D5
hatları; sokete modül takılı olmadığı için (fotoğrafta boş) zarar vermedi.
Saat (23) ve LED (84) iki kartta tesadüfen aynıydı; LED bu yüzden yanıp söndü.
