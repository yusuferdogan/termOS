# A-C4E6 şema kontrol listesi

Aşama 1'e başlamadan önce FPGA kartının şemasından ya da satıcının pin
tablosundan aşağıdakiler bulunacak. Pin numaraları **tahmin edilmez**; bulunan
değerler `fpga/quartus/pins.tcl` içine yazılır ve kaynağı (şema sayfası, tablo)
buraya not edilir.

Kaynak belge: _(dosya adı / link buraya)_

## 1. Kartın kendisi

- [ ] FPGA çipinin üstündeki tam yazı: `__________`
      (`CLAUDE.md` EP4CE10E22C8N diyor; kartın adındaki "C4E6", EP4CE6 olabileceğini
      düşündürüyor. EP4CE6'da 30 M9K var, EP4CE10'da 46. Grafik modunun bellek
      bütçesi buna bağlı.)
- [ ] Konfigürasyon flash çipinin üstündeki yazı: `__________` (EPCS4, EPCS16, W25Q.. gibi)
- [ ] Osilatör frekansı 50 MHz mi: `____`

## 2. Aşama 1 için gerekenler (VGA renk çubukları)

| Sinyal | FPGA pini | Not |
|---|---|---|
| `clk_50m` | | |
| `rst_n` | | Butona basılınca seviye: 0 mı 1 mi? `____` |
| `vga_hs` | | |
| `vga_vs` | | |
| `vga_r` | | Kanal başına kaç bit? `____` |
| `vga_g` | | |
| `vga_b` | | |
| `buzzer` | | Hangi seviyede ötüyor: 0 mı 1 mi? `____` |

- [ ] VGA renk bit sayısı (kanal başına 1 bit ise 8 renk; 5-6-5 gibi ise daha fazla)
- [ ] Buzzer transistörle mi sürülüyor, kartta buzzer jumper'ı var mı

## 3. Aşama 3–6 için gerekenler

| Sinyal | FPGA pini | Not |
|---|---|---|
| `ps2_clk` | | |
| `ps2_data` | | Hatlarda pull-up direnci var mı? `____` |
| `uart_rx` | | Seri port RS232 (MAX3232, DB9) mi, USB-seri (CH340 vb.) mi? `____` |
| `spi_sck` | | STM32 PB13'e gidecek |
| `spi_mosi` | | STM32 PB15'e gidecek |
| `spi_miso` | | STM32 PB14'e gidecek |
| `spi_nss` | | STM32 PB12'ye gidecek |
| `key_irq` | | STM32 PB11'e gidecek |

- [ ] SPI ve `key_irq` için genişleme başlığından 5 boş pin seçildi; bu pinler
      kartta başka bir bileşene (LED, SDRAM, 7 segment vb.) bağlı değil
- [ ] Genişleme başlığında GND pini bulundu: `____`
- [ ] Genişleme başlığının G/Ç gerilimi 3,3 V

## 4. Diğer

- [ ] Kartın güç girişi (USB mi, adaptör mü, kaç volt): `____`
- [ ] Kullanılan pinlerden herhangi biri çift amaçlı konfigürasyon pini mi
      (nCEO, DATA0, DCLK vb.); öyleyse Quartus'ta ayrıca ayar gerekir
