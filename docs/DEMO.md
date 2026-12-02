# DEMO.md — Gösterim notları

Yaklaşık 6–8 dakikalık bir gösterim. Her adımda **ne yazılacağı**, **ne görülmesi
gerektiği** ve **neyi gösterdiği** yazılıdır.

## 0. Hazırlık (gösterimden önce)

1. Kablolar: 6 jumper (NSS, MOSI, SCK, MISO, KEY_IRQ, GND; tablo `README.md`'de),
   VGA kablosu monitöre, FPGA kartının adaptörü takılı. **3,3 V pinleri bağlı değil.**
2. FPGA: tasarım kartın konfigürasyon flash'ında kayıtlıdır (`make flash` ile yazıldı),
   kart enerjilenince kendiliğinden yüklenir; USB-Blaster gerekmez. (RTL değiştiyse ya da
   açılış ekranı gelmiyorsa: USB-Blaster takılıyken `cd fpga && make flash`; yalnızca
   denemek için geçici yükleme `make program`.) Monitörde açılış ekranı ("TermOS" başlığı, renk örnekleri)
   görünür; kart üstü LED1 saniyede bir yanıp söner.
3. Tek USB kablosu varsa şimdi kabloyu Discovery'ye tak. Firmware zaten yüklüyse
   yeniden yüklemek gerekmez; değilse `cd stm32 && make flash`.
4. Klavye: PS/2 klavye yoksa PC'de `python tools/termkey.py` aç (çıkış: Ctrl+]).
   Bu pencereye yazılan her tuş karta gider.
5. Discovery'de siyah RESET'e bas.

Sorun çıkarsa: en alttaki "Sorun giderme".

## 1. Açılış (30 sn)

**Görülen:** `ktest` listesi, 17 satır, hepsi `PASS`; ardından açılış betiği `/etc/rc`'nin
çıktısı ve `termos:/home$` istemi. (Yeni formatlanmış diskte `/etc/rc` karşılama yazısını,
`/etc/motd`'yi basar; karttaki disk eski bir kayıttan geliyorsa içerik farklı olabilir:
gösterimden önce `cat /etc/rc` ile bak.)

**Anlatılacak:** Çekirdek assembly ile yazıldığı için PC'de sınanamıyor; bu yüzden her
açılışta kartın üstünde kendi kendini sınıyor (zamanlayıcı, kilitler, sistem çağrıları,
dosya sistemi, FPGA grafik katmanı). İstemden önceki satırlar, açılışta
otomatik çalışan `/etc/rc` betiğinden geliyor.

## 2. Shell ve dosya sistemi (1,5 dk)

```
help
ls -l /
cat /etc/rc
echo merhaba dunya > not.txt
cat not.txt
echo ikinci satir >> not.txt
mkdir proje
mv not.txt proje/
ls -l proje
df
```

**Görülen:** komut listesi; kök klasörde `dev`, `proc`, `etc`, `home`; dosyanın
oluşması, eklenmesi, taşınması; `df`'te blok ve inode kullanımı.

**Anlatılacak:** TermFS bizim dosya sistemimiz: 48 KB'lik "disk" RAM'de duruyor (süper
blok, bitmap, 64 inode, 90 veri bloğu). Yukarı ok ile komut geçmişi gösterilebilir.

## 3. "Her şey dosyadır" (1 dk)

```
ls /dev
echo on > /dev/led_blue
cat /dev/led_blue
echo off > /dev/led_blue
cat /proc/tasks
cat /proc/uptime
free
```

**Görülen:** Discovery'deki **mavi LED** yanar ve söner; görev listesi (idle, klavye,
sync, shell) yığın kullanımı ve CPU süresiyle.

**Anlatılacak:** LED bir dosya; `ps` komutu aslında `/proc/tasks` dosyasını okuyor.
Shell ayrıcalıksız çalışır: donanıma yalnızca `svc` sistem çağrılarıyla ulaşır.

## 4. Editör ve kalıcılık (1,5 dk)

```
edit demo.txt
```

Birkaç satır yaz, **Ctrl+S** (kaydet), **Ctrl+Q** (çık). Sonra:

```
cat demo.txt
sync
```

**Görülen:** tam ekran editör (üstte dosya adı, altta kısayollar); `sync` sırasında sağ
üstte `[SYNC]` ve turuncu LED, yaklaşık 1 saniye.

Şimdi Discovery'de **RESET**'e bas, açılınca:

```
cat demo.txt
```

**Görülen:** dosya duruyor.

**Anlatılacak:** `sync`, RAM'deki disk görüntüsünü flash'a "snapshot" olarak yazar
(iki sektör dönüşümlü, CRC'li; yarım yazım eski kaydı bozmaz). `sync` sırasında sistem
~1 sn donar çünkü flash silinirken işlemci flash'tan kod okuyamaz; ekran bozulmaz çünkü
görüntüyü FPGA üretir.

## 5. Betik (30 sn)

```
echo echo betikten merhaba > b.sh
echo led yesil on >> b.sh
sh b.sh
```

**Görülen:** yazı ve yeşil LED.

## 6. Çoklu görev: `top` (30 sn)

```
top
```

**Görülen:** saniyede bir yenilenen görev listesi, %CPU çubukları (sistem boştayken zamanın neredeyse tamamı idle görevinde). `q` ile çıkış.

**Anlatılacak:** preemptive zamanlayıcı; boşta görev `WFI` ile işlemciyi uyutur.

## 7. Grafik: `cube` (1 dk)

```
cube
```

**Görülen:** siyah zeminde dönen, altı yüzü farklı renkte dolu küp; üst satırda
kısayollar ve `FPS: 59`. Ok tuşları dönme hızını/yönünü değiştirir, `w` tel kafese
geçirir, `q` çıkar.

**Anlatılacak:** İş bölümü gerçek ekran kartlarındaki gibi: STM32 köşeleri döndürür,
perspektifle izdüşürür ve arkaya bakan yüzleri eler (FPU ile); FPGA üçgenleri piksel
piksel boyar (kenar fonksiyonları, çarpmasız) ve vsync'te tampon değiştirir. Üstteki
yazı metin katmanıdır, grafiğin üstüne bindirilir. 59 FPS = monitörün tam kare hızı.

## 7b. Oyun ve ekran koruyucu (isteğe bağlı, 1 dk)

```
snake
```

**Görülen:** mavi çerçeve içinde yeşil yılan (başı sarı), kırmızı yem; üstte skor. Oklar
(ya da `wasd`) yön, `p` duraklat, `q` çıkış. Duvara ya da kendine çarpınca "OYUN BITTI";
`r` yeniden başlatır.

**Ekran koruyucu:** shell isteminde 60 saniye hiçbir tuşa basma: küp kendiliğinden
dönmeye başlar. Herhangi bir tuşa bas: metin ekranı kaldığı yerden geri gelir (o tuş
komut satırına yazılmaz).

**Anlatılacak:** oyun metin modunda ve yalnızca sistem çağrılarıyla yazıldı (süreli tuş
bekleme: `poll`). Ekran koruyucu yalnızca grafik katmanını açar; metin belleği FPGA'da
olduğu gibi durduğu için ekranı saklayıp geri yüklemek gerekmez.

## 8. Panik ekranı (30 sn, en sona)

```
panic
```

**Görülen:** mavi ekran: neden ("tanimsiz komut (UNDEFINSTR)"), hangi görev, yazmaç dökümü; dört
LED yanar. Çıkış: RESET.

**Anlatılacak:** HardFault işleyicisi; bellek koruması olmadığı için hata olunca bütün
sistem bilerek durur. RESET'ten sonra az önce `sync` edilen dosyalar yine durur
(`panic` kaydetmez).

## Yedek plan (donanım çalışmazsa)

- `cd fpga && make sim` : 11 testbench PASS; `make frame` ve `docs/img/` altındaki
  kareler simülasyondan alınan gerçek VGA çıktılarıdır.
- `cd stm32 && make test` : 9 test takımı; shell, editör, `cube` ve `snake` PC'de gerçek VFS +
  TermFS ile çalıştırılır.
- `docs/img/stage2_monitor.jpg` : monitör fotoğrafı (Aşama 2).

## Sorun giderme

| Belirti | Olası neden / yapılacak |
|---|---|
| Monitörde "sinyal yok" | FPGA yüklenmemiş: adaptörü kontrol et, gerekirse `make program` / `make flash`. K5 (DEV-OE) basılıyken renk çubukları çıkıyorsa VGA yolu sağlam |
| Açılış ekranı var ama STM32'den yazı gelmiyor, kırmızı LED yanık | SPI kabloları ya da GND; FPGA yeniden yüklendiyse Discovery'ye RESET |
| ktest'te `grafik (/dev/gfx)` FAIL | FPGA'da eski tasarım var: `make build && make program` |
| `make flash` "device busy" / bağlanamıyor | `termkey.py` açık: Ctrl+] ile kapat |
| `make program` "cable not detected" | USB-Blaster takılı değil |
| Tuşlar gitmiyor | `termkey.py` penceresi seçili mi; Discovery'nin USB kablosu takılı mı |
| Buzzer ötüyor | Bu kartta FPGA'dan tamamen susturulamıyor (`docs/PIN_CHECKLIST.md`) |
| K1 (nCONFIG) butonuna basıldı | FPGA flash'tan yeniden yüklenir (ekran temizlenir, açılış ekranı gelir); Discovery'de RESET'e bas. Reset için K4 (DEV-CLR) kullanılır |
