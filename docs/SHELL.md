# Shell: TermOS komut satırı (Aşama 11)

Kaynak: `stm32/src/apps/shell.c` (komutlar, ayrıştırma, betikler),
`stm32/src/apps/lineedit.c` (satır düzenleyici).
PC testleri: `stm32/tests/test_shell.c` (`make test`).

## 1. Kavramlar

**Shell nedir.** Klavyeden bir satır okuyup onu bir komuta çeviren programdır.
TermOS'ta shell **ayrıcalıksız bir uygulamadır**: çekirdeğin ya da sürücülerin
hiçbir fonksiyonunu çağırmaz, yalnızca sistem çağrılarını (`sys_open`,
`sys_read`, `sys_write`, ...) kullanır. Ekran ve klavye de onun için birer
dosyadır (`/dev/tty`).

**Bir satırın yolculuğu.**

```
 tuşlar ─► satır düzenleyici ─► ayrıştırıcı ─► komut tablosu ─► komut fonksiyonu
           (oklar, geçmiş)      (sözcükler,    (ad → fonksiyon)  (sistem çağrıları)
                                 tırnak, >, #)
```

Örnek: `echo "merhaba dünya" > not.txt   # deneme`

1. Ayrıştırıcı satırı sözcüklere böler: `echo`, `merhaba dünya` (tırnak içi tek
   sözcük). `>` işaretinden sonraki sözcük yönlendirme hedefidir: `not.txt`.
   `#` ile başlayan kısım yorumdur, atılır.
2. `echo` komut tablosunda bulunur.
3. Shell `not.txt`'yi açar ve "geçerli çıkış"ı ona çevirir.
4. `echo` yazısını geçerli çıkışa yazar; ekran yerine dosyaya gider.
5. Shell dosyayı kapatır, çıkışı yeniden ekrana çevirir.

**Yönlendirme neden her komutta çalışır.** Komutlar çıktılarını doğrudan
ekrana değil shell'in `out()` fonksiyonuna verir. Unix'te bunu çekirdek yapar
(`dup2`: fd 1'i başka dosyaya bağlar); TermOS'ta o çağrı olmadığı için shell
kendi içinde yapar. Hata iletileri her zaman ekrana gider; dosyaya giden çıktıya
renk kodu yazılmaz.

**Derlenmiş program yok.** Her komut `shell.c` içindeki bir fonksiyondur
(yerleşik komut). Diskten program yükleyip çalıştırma kapsam dışıdır.

**Betik.** İçinde komutlar olan bir metin dosyası. `sh dosya` onu satır satır,
klavyeden yazılmış gibi çalıştırır. Açılışta `/etc/rc` kendiliğinden çalışır.

## 2. Komutlar

| Komut | İş |
|---|---|
| `help [komut]` | komut listesi |
| `ls [-l] [yol]` | klasörü listeler; `-l` tür (`d` klasör, `c` aygıt, `-` dosya) ve boyut |
| `cd [yol]` | çalışma dizini; boşsa `/home` |
| `pwd` | çalışma dizinini yazar |
| `cat dosya...` | dosyaları basar |
| `echo [yazı...]` | yazıyı basar |
| `mkdir yol...`, `rm yol...`, `touch yol...` | klasör oluştur / dosya ya da boş klasör sil / boş dosya oluştur |
| `mv eski yeni` | taşı, yeniden adlandır (hedef varsa hata) |
| `sh dosya` | betik çalıştırır |
| `edit dosya` | tam ekran metin editörü (`docs/EDIT.md`) |
| `top` | canlı görev listesi ve %CPU; `q` çıkar (`docs/PANIC.md` bölüm 4) |
| `reboot` | dosya sistemini kaydeder ve kartı yeniden başlatır |
| `panic` | bilerek hata oluşturur: panik ekranı (kaydetmez; çıkış RESET düğmesi) |
| `sync` | dosya sistemini flash'a kaydeder |
| `df`, `ps`, `free`, `uptime` | `/proc/fs`, `/proc/tasks`, `/proc/meminfo`, `/proc/uptime` dosyalarını basar |
| `led [renk on\|off]` | kart LED'leri (`yesil`, `turuncu`, `kirmizi`, `mavi`); boşsa durumları |
| `color [renk]` | yazı rengi; boşsa renk listesi |
| `clear` | ekranı temizler |
| `cube [-w]` | dönen 3B küp (`-w`: tel kafes). Oklar dönme hızı, `w` tel kafes aç/kapa, `q` çıkış. Ayrıntı: `docs/GFX.md` |
| `snake` | yılan oyunu. Oklar / `wasd` yön, `p` duraklat, `r` yeniden (oyun bitince), `q` çıkış |

Henüz yazılmamış olanlar tabloda durur ve "henüz yazılmadı" der: `accel`.

**Ekran koruyucu:** istemde 60 sn tuşa basılmazsa küp döner; ilk tuşta ekran olduğu gibi
geri gelir, o tuş satıra yazılmaz (ayrıntı: `GFX.md` bölüm 5).

`edit`, `top`, `cube`, `snake`, `reboot` ve `panic` yalnızca klavyeden çalışır: betik içinden ya da
yönlendirmeyle çalışmazlar (`/etc/rc` içindeki bir `reboot` kartı sonsuz döngüye sokardı).

Yeni komut eklemek: bir `cmd_*` fonksiyonu yaz, `commands[]` tablosuna bir
satır ekle (ad, kullanım, açıklama, fonksiyon, en az / en çok argüman).

## 3. Satır kuralları

| Konu | Kural |
|---|---|
| Sözcük | boşluk ya da tab ile ayrılır; satırda en fazla 8 sözcük (komut adı dahil) |
| Tırnak | `"a b"` tek sözcüktür; içindeki `>` ve `#` sıradan karakterdir |
| Yorum | sözcük başındaki `#` satırın kalanını yok sayar (`a#b` yorum değildir) |
| Yönlendirme | `> dosya` üzerine yazar, `>> dosya` sona ekler; satırda bir tane olabilir; `> dosya` tek başına boş dosya oluşturur |
| Satır boyu | en fazla 127 karakter |
| Hata | kırmızı ileti; komut negatif hata kodu döndürür |

Kullanım hatasında (yanlış argüman sayısı, bilinmeyen komut) yönlendirme
dosyası **açılmaz**: `cat > a.txt` var olan `a.txt`'yi boşaltmaz.

## 4. Betikler

- Boş satırlar ve `#` ile başlayan satırlar atlanır.
- Hatalı satır betiği durdurmaz; ileti `dosya:satır:` ile başlar.
- Betik başka betik çağırabilir; en fazla 3 düzey (`/etc/rc` → `sh a` → `sh b`).
  Kendini çağıran betik bu sınırda durur.
- `sh betik > dosya` betiğin bütün çıktısını dosyaya alır; içerideki
  yönlendirmeler kendi dosyalarına gider.
- 127 karakterden uzun satır atlanır (ileti basılır). Windows satır sonları
  (`\r\n`) kabul edilir.
- Değişken, koşul, döngü yok.

## 5. Satır düzenleyici

Shell tty'yi **ham kipe** alır (her tuş anında gelir, yankıyı shell yapar);
kanonik kipte ok tuşları kullanılamadığı için.

| Tuş | İş |
|---|---|
| Sol / Sağ, Home / End (Ctrl+A / Ctrl+E) | imleci taşır |
| Backspace, Delete | siler |
| Yukarı / Aşağı | geçmiş (son 8 komut; boş satır ve aynı komutun tekrarı saklanmaz) |
| Ctrl+U | satırı boşaltır |
| Ctrl+C | satırı atar |
| Ctrl+L | ekranı temizler, satır kalır |

Satır tek ekran satırında gösterilir; sığmazsa yatay kayar ve görünmeyen
kısım `<` / `>` ile işaretlenir. Çizim için her tuşta satırın görünen kısmı
baştan yazılır (`\r`, `ESC[nC`, karakterler, `ESC[K`). İstemdeki yol 40
karakterden uzunsa başı `...` olur.

## 6. Açılış sırası

```
 init görevi: "TermOS aciliyor", ktest (her açılışta), sync ve shell görevlerini başlatır
 shell      : başlık satırı → /etc/rc (varsa) → cd /home (varsa) → istem
```

Varsayılan `/etc/rc` yalnızca `cat /etc/motd` çalıştırır. Dosya sistemi flash'ta
kalıcı olduğu için **daha önce kaydedilmiş bir kartta eski `/etc/rc` durur**;
yenisi yalnızca flash boşken (ilk format) yazılır.

## 7. Olmayanlar

Boru (`|`), giriş yönlendirme (`<`), değişkenler, joker karakterler (`*`),
Tab ile tamamlama, arka planda çalıştırma, tek tırnak ve `\` kaçışı.
