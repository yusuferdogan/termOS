# Araç zinciri

Geliştirme makinesi: Windows 11. Aşağıdaki sürümler 2026-11-22 tarihinde komut
çıktılarından okundu.

## Kurulu araçlar

| Araç | Sürüm | Nereden | Ne için |
|---|---|---|---|
| Python | 3.12 | python.org kurulumu | hook, yardımcı scriptler (`tools/`) |
| Git | 2.55.0 | Git for Windows | sürüm kontrolü |
| GNU Make | 4.4.1 | MSYS2 (`make`) | STM32 derlemesi, `make test` |
| gcc (PC) | 16.2.0 | MSYS2 UCRT64 | PC'de birim testleri |
| arm-none-eabi-gcc | 16.1.0 | MSYS2 UCRT64 | STM32 için C ve assembly |
| Icarus Verilog (`iverilog`, `vvp`) | 13.0 | MSYS2 UCRT64 | Verilog simülasyonu |
| GTKWave | kurulu (sürüm okunmadı) | MSYS2 UCRT64 | dalga formu görüntüleme |
| OpenOCD | 0.12.0 | MSYS2 UCRT64 | STM32'ye yükleme ve hata ayıklama |
| Quartus Prime Lite | 24.1std.0 Build 1077 | Altera | FPGA sentezi ve programlama |

- `arm-none-eabi-gcc`, Cortex-M4 hard-float çoklu kütüphanesini içeriyor
  (`thumb/v7e-m+fp/hard`).
- OpenOCD ile `board/stm32f4discovery.cfg` geliyor.
- Quartus'ta Cyclone IV E aygıt desteği kurulu.
- `st-flash` kurulu değil; yükleme OpenOCD ile yapılacak.
- `C:\iverilog` altında eski bir Icarus Verilog 12.0 daha var. PATH'te değil,
  kullanılmıyor.

## PATH

Kullanıcı PATH'ine eklenenler:

```
C:\msys64\ucrt64\bin
C:\msys64\usr\bin
C:\altera_lite\24.1std\quartus\bin64
```

## Kurulum (sıfırdan kuracak biri için)

1. MSYS2: `winget install MSYS2.MSYS2`
2. "MSYS2 UCRT64" kabuğunda:
   ```
   pacman -S make mingw-w64-ucrt-x86_64-gcc mingw-w64-ucrt-x86_64-arm-none-eabi-gcc mingw-w64-ucrt-x86_64-iverilog mingw-w64-ucrt-x86_64-gtkwave mingw-w64-ucrt-x86_64-openocd
   ```
3. Quartus Prime Lite (Cyclone IV aygıt desteğiyle).
4. Sürücüler: ST-LINK (STSW-LINK009) ve USB-Blaster
   (`<quartus>\drivers\usb-blaster`).
5. Yukarıdaki üç klasörü PATH'e ekle, terminali yeniden aç.

## Kart bağlantı kontrolleri

İkisi de yalnızca okuma yapar, karta bir şey yazmaz.

### FPGA kartı (USB-Blaster, JTAG)

```
jtagconfig -n
```

2026-11-22 çıktısı:

```
1) USB-Blaster [USB-0]
  020F10DD   10CL006(Y|Z)/10CL010(Y|Z)/..
```

- `020F10DD` kimliği EP4CE6, EP4CE10 ve Cyclone 10 LP eşdeğerlerinde ortaktır;
  JTAG'den hangisi olduğu ayırt edilemez. Kullanıcı çipin üstündeki yazıyı okudu:
  `EP4CE10E22C8N`.
- "Unable to read device chain - JTAG chain broken" hatası: FPGA kartı enerjisiz.
  USB-Blaster kartı beslemez.
- Kart enerjilenince konfigürasyon flash'ındaki (EPCS16 / M25P16) tasarım yüklenir.
  2026-12-02'ye kadar bu fabrika demosuydu (7 segmentte "7654 3210", buzzer öter); o gün
  `make flash` ile TermOS tasarımı yazıldı, **fabrika demosu silindi** (yedeği alınmadı).
- K1 "nCONFIG" butonu FPGA'yı flash'tan yeniden yükler; `make program` ile geçici
  yüklenmiş tasarım silinir.
- Kalıcı yükleme: `quartus_cpf` `.sof` dosyasını `.jic`'e çevirir (flash türü EPCS16, kart
  baskısından; programlayıcının okuduğu silikon kimliği 0x14 bunu doğruladı), `quartus_pgm`
  JTAG üzerinden FPGA'ya geçici bir "Serial Flash Loader" koyup flash'ı siler, yazar ve
  CRC ile doğrular (~20 sn). Bu yükleyici Quartus'un programlama aracıdır, tasarımın
  parçası değildir.

### Discovery kartı (ST-LINK, SWD)

```
openocd -f board/stm32f4discovery.cfg -c "init; targets; mdw 0xE0042000; flash probe 0; shutdown"
```

2026-11-22 çıktısından:

| Okunan | Değer |
|---|---|
| Programlayıcı | STLINK V2J38M27, VID:PID 0483:374B |
| İşlemci | Cortex-M4 r0p1 |
| Aygıt kimliği | `0x10076413` (0x413 = STM32F405/407 ailesi) |
| Flash | 1024 KiB |
| Hedef gerilimi | 2,89 V |

Hedef gerilimi 3,3 V değil yaklaşık 3 V ölçüldü. Discovery kartının VDD
değeri UM1472'den doğrulanacak (Aşama 4); FPGA tarafı 3.3-V LVTTL.

## Donanım notu

Tek mini-B USB kablo var; kartlar sırayla takılıyor. Aşama 4'ten itibaren iki
kartın aynı anda enerjili olması gerekiyor (ikinci kablo alınacak).
