# Panik ekranı, `top`, `reboot` (Aşama 13)

Kaynak: `stm32/src/kernel/panic.S` (hata işleyicisi ve panik ekranı, assembly),
`stm32/src/apps/top.c` (C, yalnızca sistem çağrıları), `kernel/svc.S`
(`reboot`, `panic` çağrıları), `tty/tty.c` (`tty_poll`).
PC testleri: `stm32/tests/test_top.c` (`make test`).

## 1. Kavramlar

**Hata istisnası (fault).** İşlemci yapamayacağı bir şey istendiğinde (tanımsız
komut, olmayan bir adrese erişim, bozuk bir dönüş adresi) çalışan kodu yarıda
keser ve özel bir kesmeye girer: **HardFault**. Bu bir "çökme"dir; normal
kesmelerden farkı, kesilen koda geri dönmenin anlamı olmamasıdır.

**İşlemci ne bırakır.** Kesmeye girerken işlemci, kesilen kodun 8 yazmacını o
kodun yığınına kendisi kaydeder: R0–R3, R12, LR, **PC** ve xPSR. Buradaki PC,
hataya yol açan komutun adresidir. Ayrıca hata türünü birkaç durum yazmacına
yazar:

| Yazmaç | İçerik |
|---|---|
| CFSR | hatanın türü, bit bit (ör. bit 16 UNDEFINSTR = tanımsız komut) |
| HFSR | bit 30 (FORCED) = başka bir hata HardFault'a yükseltildi |
| BFAR | erişilemeyen adres (CFSR'de PRECISERR varsa geçerli) |

**Panik ekranı** bu bilgileri okunur halde gösterip sistemi durdurmaktır
(Windows'un mavi ekranı, Linux'un "kernel panic"i). Amaç hatayı gizlemek değil,
bulunabilir kılmak: ekrandaki PC değeri `build/termos.lst` dosyasında aranınca
hatanın olduğu satır bulunur.

Örnek: `panic` komutu çekirdekte `udf #0` (tanımsız komut) çalıştırır. Ekranda
"Neden: tanimsiz komut (UNDEFINSTR)", "Gorev: 4 shell" ve PC'de `k_panic_trigger`
etiketinin adresi görünür.

**Neden bütün sistem duruyor.** Büyük işletim sistemleri yalnızca hatalı programı
öldürür, çünkü bellek koruması (MMU/MPU) o programın başkasının belleğini
bozamadığını garanti eder. TermOS'ta MPU yok: hatalı görev çekirdeğin verisini de
bozmuş olabilir. Bu yüzden hangi görev olursa olsun sistem durur.

## 2. Panik işleyicisinin adımları (`panic.S`)

1. Kesmeleri kapatır. R4–R11'i (işlemcinin kaydetmediği yarı) hemen saklar.
2. `EXC_RETURN` bit 2'ye bakıp kaydın hangi yığında olduğunu bulur (görev: PSP,
   çekirdek/kesme: MSP). Adres geçerli bir bellekte değilse (yığın işaretçisi
   bozulmuşsa) kaydı okumaz, ekranda uyarı gösterir.
3. Kaydı ve CFSR, HFSR, BFAR, MMFAR'ı `k_panic_info`'ya kopyalar.
4. MSP'yi başa sarar (bundan sonrası sağlam bir yığında çalışır).
5. Dört LED'i yakar (monitör olmasa da görünür).
6. Dökümü önce RAM'deki `k_panic_text`'e (16 × 80 karakter) yazar, sonra ekranı
   maviye boyayıp oradan FPGA'ya gönderir. Yarıda kalmış bir SPI çerçevesi varsa
   önce kapatılır; GPU kilidi **alınmaz** (kilit, yarıda kesilen görevde kalmış
   olabilir).
7. Sonsuz döngüde durur. Yalnızca siyah RESET düğmesi çıkarır.

`k_panic_info` ve `k_panic_text` RAM'de durduğu için ST-LINK ile de okunabilir
(monitör yokken hata ayıklama).

Sınırlar: SPI kurulmadan önce (açılışın ilk milisaniyelerinde) olan bir hatada
yalnızca LED'ler yanar. Yığın taşması ayrı ele alınır: PendSV kanaryayı bozuk
bulursa görevi durdurur (`docs/KERNEL.md` bölüm 5), panik ekranı açılmaz.
Panik bir çökmedir: kaydedilmemiş dosya değişiklikleri kaybolur.

## 3. Yeni sistem çağrıları

| No | Çağrı | Açıklama |
|---|---|---|
| 19 | `reboot()` | İşlemciyi resetler (AIRCR.SYSRESETREQ). Bu yazmaca yalnızca ayrıcalıklı kod yazabildiği için sistem çağrısıdır. Kaydetmez; `reboot` komutu önce `sync` çağırır. FPGA resetlenmez. |
| 20 | `panic()` | Çekirdekte bilerek tanımsız komut çalıştırır; gerçek bir HardFault oluşur. |
| 21 | `poll(fd, ms)` | fd'den okumak beklemeden mümkün mü: 1 evet, 0 süre doldu. Yalnızca `/dev/tty` bekletir. `ms = 0`: hiç bekleme. |

**Neden `poll`.** `read` tuş gelene kadar bekler. `top` gibi bir program hem
ekranı kendiliğinden yenilemek hem de tuşa bakmak ister. `poll(0, 1000)` "en
fazla 1 saniye bekle, tuş gelirse hemen dön" demektir. Aşama 14'teki `cube`
aynı çağrıyı `ms = 0` ile kullanacak (animasyon sürerken ok tuşlarına bakmak).

## 4. `top`

```
 top   calisma suresi 0:12:34   yenileme 1 sn                          q: cikis

 NO  AD              DURUM       ONC  YIGIN         %CPU
  0  idle            hazir         0  72/512       97.3  ###################
  1  klavye          bekliyor      3  96/1024       0.2
  3  sync            uyuyor        2  96/2048       0.0
  4  shell           calisiyor     2  960/2048      2.5

 gorev: 4   islemci mesgul: %  2.7   (kalan: idle)
```

**%CPU nasıl ölçülüyor.** Çekirdek her tick'te (1 ms) o anda çalışan görevin
sayacını bir artırır (`k_task_ticks`, `SysTick_Handler`). `/proc/tasks` bu
sayacı `CPU(ms)` sütununda verir. `top` saniyede bir dosyayı okur ve iki okuma
arasındaki **farkı** oranlar. İlk karede önceki okuma olmadığı için açılıştan
beri ortalama görünür.

Bu bir **örneklemedir**: 1 ms'den kısa süren işler (ör. klavye görevinin 20 ms'de
bir yaptığı kısa yoklama) tick anına denk gelmezse hiç sayılmaz. Gerçek işletim
sistemlerindeki tick tabanlı ölçüm de böyledir.

`idle` görevinin payı boş kalan işlemci zamanıdır. `top` çalışırken kendi
harcadığı zaman `shell` satırında görünür (ayrı bir görev değil, shell'in içinde
çalışan bir fonksiyon).

Tuşlar: `q`, `Esc`, Ctrl+C çıkar; başka tuş beklemeden yeniler. `top` betikten
ve yönlendirmeyle çalışmaz (`edit` gibi).

## 5. Yanıp sönen imleç

İmleç FPGA'da üretilir (Aşama 3: CURSOR komutu, mod 2 = yanıp sönen, ~1,9 Hz);
konsol Aşama 7'den beri her yazmadan sonra imleci bu modda konumlandırır.
`ESC[?25l` gizler, `ESC[?25h` geri açar (`top` ve panik ekranı gizler).
