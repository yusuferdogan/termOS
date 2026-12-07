# TermOS — STM32 + FPGA terminal bilgisayar

İki karttan oluşan küçük bir "retro bilgisayar": **STM32F407G-DISC1** üzerinde sıfırdan
yazılmış mini bir işletim sistemi çalışır, **Cyclone IV FPGA** (A-C4E6, EP4CE10) ise onun
ekran kartıdır. İkisi SPI ile konuşur; sonuç, VGA monitörde 80x30 renkli metin ekranı,
dosya sistemi, shell, metin editörü ve donanımda rasterleştirilen dönen bir 3B küptür.

"Üretken Yapay Zeka ve Prompt Mühendisliği" dersi ödevidir. **Kodun tamamı Claude Code
ile yazıldı**; süreç `docs/PROMPT_LOG.md` (28 açıklamalı kayıt) ve `docs/AI_REPORT.md`
dosyalarında belgelidir.

![Simülasyondan grafik modu karesi](docs/img/stage14_gfx.png)

## Ne var

| Katman | İçerik |
|---|---|
| **FPGA "GPU"** (Verilog-2001, hazır IP yok) | VGA 640x480 zamanlama, 80x30 metin modu (CP437, 8x16 font), donanımsal scroll ve imleç, SPI slave + komut çözücü, PS/2 alıcı, 160x120 çift tamponlu grafik katmanı, çizgi ve dolu üçgen çizen rasterizer |
| **Çekirdek** (ARM Thumb-2 assembly) | preemptive zamanlayıcı (4 öncelik, 8 görev), PendSV bağlam değişimi, FPU bağlamı, mutex / semafor / mesaj kuyruğu, SVC sistem çağrıları (22 çağrı), ayrıcalıksız görevler, panik ekranı |
| **Sürücüler** (assembly) | SPI2, GPU, grafik, klavye, flash, LED, GPIO |
| **Sistem** (C11) | tty + ANSI konsol, VFS, devfs, procfs, **TermFS** (kendi dosya sistemimiz, RAM'de çalışır, flash'a snapshot alır) |
| **Uygulamalar** (C, yalnızca sistem çağrıları) | shell (geçmiş, yönlendirme, betikler), `edit`, `top`, `cube`, `snake`; 60 sn boşta kalınca ekran koruyucu |

Mimari şeması ve bütün tasarım kararları: [`CLAUDE.md`](CLAUDE.md).

## Donanım

- STM32F407G-DISC1 (kart üstü ST-LINK ile)
- A-C4E6 FPGA kartı (Cyclone IV EP4CE10E22C8N), USB-Blaster, VGA monitör
- 6 jumper kablo (bağlantı tablosu: `CLAUDE.md` bölüm 4; pinlerin kaynağı ve doğrulama
  durumu: [`docs/PIN_CHECKLIST.md`](docs/PIN_CHECKLIST.md))

| Sinyal | STM32 | FPGA (J4) |
|---|---|---|
| NSS | PB12 | P43 |
| MOSI | PB15 | P46 |
| SCK | PB13 | P50 |
| MISO | PB14 | P51 |
| KEY_IRQ | PB11 | P53 |
| GND | GND | GND |

İki kart kendi beslemesini kullanır; **3,3 V pinleri birbirine bağlanmaz**, yalnızca GND ortaktır.

## Derleme ve çalıştırma

Araçlar ve kurulum: [`docs/TOOLCHAIN.md`](docs/TOOLCHAIN.md) (arm-none-eabi-gcc, OpenOCD,
Icarus Verilog, Quartus Prime Lite, Python).

```sh
# FPGA
cd fpga
make sim        # 11 testbench (Icarus Verilog)
make build      # Quartus derlemesi + pin denetimi
make program    # JTAG ile yükle (geçici: güç kesilince silinir)
make flash      # konfigürasyon flash'ına yaz (kalıcı: kart bu tasarımla açılır)

# STM32
cd stm32
make test       # PC'de 9 birim testi takımı
make            # firmware
make flash      # ST-LINK ile yükle
```

Klavye: PS/2 klavye FPGA kartına takılır. PS/2 klavye yoksa PC'den tuş gönderilebilir:
`python tools/termkey.py` (ST-LINK üzerinden; çıkış Ctrl+]).

Adım adım gösterim: [`docs/DEMO.md`](docs/DEMO.md).

## Doğrulama durumu

| Ne | Nasıl | Sonuç |
|---|---|---|
| FPGA modülleri | 11 kendini kontrol eden testbench | PASS |
| Taşınabilir C kodu | 9 PC test takımı, ~67 000 kontrol | PASS |
| Çekirdek ve sürücüler | kartta açılışta çalışan `ktest`, 17 test | 17/17 PASS |
| FPGA kaynakları | Quartus raporu | 2282 / 10320 LE, 29 / 46 M9K, Fmax 76 MHz |
| Firmware | `arm-none-eabi-size` | ~46 KB kod |
| Monitörde | kullanıcı gözlemi (her aşamada) | metin, shell, editör, kalıcı dosyalar, panik ekranı, `top`, 59 FPS dönen küp, `snake`, ekran koruyucu |

**Bilinen eksikler** (dürüst liste):

- PS/2 yolu simülasyonda ve `ktest` ile sınandı ama **gerçek bir PS/2 klavyeyle
  denenmedi** (klavye bulunamadı); gösterimde tuşlar `termkey.py` ile gönderilir.
- Yapılmayan opsiyonel işler: ivmeölçer (`accel`), `uart_rx`, MPU ile bellek koruması.
- Grafik 160x120 ve kanal başına 1 bit (8 renk): kenarlar basamaklıdır, dönerken 4
  piksellik adımlarla kayar.
- Aşama 10'da bir kez bir dosya kayboldu, yeniden üretilemedi, nedeni bilinmiyor
  (`docs/PROMPT_LOG.md` [017]).

## Klasörler

```
fpga/     rtl/ (Verilog), sim/ (testbench'ler), quartus/ (proje, pinler)
stm32/    src/kernel, src/drivers (assembly) · src/tty, vfs, fs, lib, apps (C) · tests/ (PC testleri)
tools/    termkey.py, tfsdump.c, font2hex.py, check_pins.py, ...
docs/     tasarım belgeleri, DEMO.md, AI_REPORT.md, PROMPT_LOG.md, prompt_log_raw.md
```

| Belge | Konu |
|---|---|
| [`docs/KERNEL.md`](docs/KERNEL.md) | zamanlayıcı, bağlam değişimi, sistem çağrıları, ktest |
| [`docs/VFS.md`](docs/VFS.md), [`docs/TERMFS.md`](docs/TERMFS.md) | dosya sistemi katmanı, disk düzeni, snapshot |
| [`docs/SHELL.md`](docs/SHELL.md), [`docs/EDIT.md`](docs/EDIT.md) | komutlar, editör |
| [`docs/PANIC.md`](docs/PANIC.md) | panik ekranı |
| [`docs/GFX.md`](docs/GFX.md) | grafik modu, rasterizer, `cube` |
| [`docs/AI_REPORT.md`](docs/AI_REPORT.md) | yapay zeka kullanım raporu |
| [`docs/TermOS_sunum.pptx`](docs/TermOS_sunum.pptx) | ders sunumu (10 slayt + 6 gizli yedek; 1:21 gösterim videosu; konuşma metni ayrı dosyada: [`docs/TermOS_sunum_notlar.txt`](docs/TermOS_sunum_notlar.txt); kart fotoğrafları ve video; ders kitabındaki kavramlarla eşleştirildi) |

## Boyut

| | Satır |
|---|---|
| Verilog (RTL) | ~2 200 |
| Verilog (testbench) | ~3 300 |
| ARM assembly | ~4 100 |
| C (sistem + uygulamalar) | ~7 200 |
| C (PC testleri) | ~5 100 |

## Lisans ve üçüncü taraf

Font: Spleen 8x16, BSD 2-Clause ([`docs/FONT_LICENSE.md`](docs/FONT_LICENSE.md)).
HAL, RTOS, hazır dosya sistemi ya da FPGA IP çekirdeği kullanılmadı.
