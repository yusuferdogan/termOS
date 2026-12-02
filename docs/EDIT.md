# edit: tam ekran metin editörü (Aşama 12)

Kaynak: `stm32/src/apps/edit.c`. PC testleri: `stm32/tests/test_edit.c`
(`make test`). Shell'den `edit dosya` ile çalışır.

## 1. Kavramlar

**Tampon.** Editör dosyanın tamamını RAM'de tek bir düz dizide tutar
(en fazla 6144 bayt = TermFS'in en büyük dosyası). Yazdıkların diske değil bu
diziye gider; diske ancak **Ctrl+S** ile yazılır. Kaydetmeden çıkarsan dosya
eski halinde kalır.

**İmleç bir sayıdır.** İmleç ekrandaki bir kutu gibi görünür ama editör için
dizideki bir konumdur (`cur`). Araya harf eklemek, o konumdan sonraki her şeyi
bir bayt sağa kaydırıp boşalan yere harfi koymaktır:

```
 önce :  m e r a b a \n          cur = 3
 'h'  :  m e r h a b a \n        sonrası bir sağa kaydı, cur = 4
```

Dosya en fazla 6 KB olduğu için bu kaydırma hissedilmez. (Büyük dosyalı
editörler bunun yerine "gap buffer" ya da satır listesi kullanır.)

**Satırlar ayrı tutulmaz.** Satır, iki `\n` arasındaki kısımdır. "İmleç
kaçıncı satırda", "bu satır nerede başlıyor" soruları dizi taranarak
cevaplanır. Enter bir `\n` ekler; satır başında Backspace bir `\n` siler ve
iki satır birleşir.

**Görüntü bir penceredir.** Ekrana 28 satır × 80 sütun sığar. Dosya daha
uzunsa editör yalnızca bir kısmını gösterir: `top` ekrandaki ilk satırın
dizideki yeridir. İmleç pencerenin dışına çıkınca `top` değişir, yani metin
kayar. Aynı şey yatayda `left` ile olur (80 sütundan uzun satırlar, 20'şer
sütunluk adımlarla).

**Ham kip.** Editör her tuşu anında görmek zorundadır (ok tuşları, Ctrl+S).
Bu yüzden tty ham kipte çalışır; shell zaten o kiptedir.

## 2. Ekran

```
 satır 1      edit: /home/not.txt  [degisti]              satir 12/40  sutun 5
 satır 2..29  metin (28 satır)
 satır 30     Ctrl+S kaydet   Ctrl+Q cik   oklar  Home/End  PgUp/PgDn
```

Alt satır bir ileti varsa onu gösterir ("Kaydedildi, bayt: 123",
"KAYDEDILEMEDI: ..."); ileti sonraki tuşta kaybolur.

Çizim: ekran silinmez, üstüne yazılır (titreme olmaz). Her tuştan sonra başlık
ve alt satır; harf yazınca yalnızca o satır; Enter, satır birleştirme ve
kaydırmada 28 satırın tamamı yeniden yazılır. Her ekran satırı tek bir
`sys_write` ile gider.

## 3. Tuşlar

| Tuş | İş |
|---|---|
| oklar | imleç; satır sonundan sağa gidince alt satıra geçer |
| Yukarı / Aşağı | sütunu korur (kısa satırdan geçip uzun satıra dönünce eski sütuna gelir) |
| Home / End | satır başı / sonu |
| PgUp / PgDn | 27 satır yukarı / aşağı |
| Enter | satırı böler |
| Backspace / Delete | soldaki / imlecin altındaki karakteri siler; satır başında / sonunda satırları birleştirir |
| Tab | 4'ün katına kadar boşluk ekler |
| **Ctrl+S** | kaydeder |
| **Ctrl+Q** | çıkar; değişiklik varsa sorar: `e` kaydet ve çık, `h` kaydetmeden çık, `Esc` vazgeç |

## 4. Kurallar ve sınırlar

- Dosya yoksa boş başlar ve ilk kayıtta oluşur.
- En fazla 6144 bayt; dolunca tuşlar eklenmez ve "Dosya dolu" yazar.
- Kaydederken dosya satır sonuyla bitmiyorsa bir `\n` eklenir (yer varsa).
- Gösterilemeyen baytlar (tab, `\r`, 0x80 üstü) ekranda `.` görünür ama
  dosyada korunur.
- Klasör ve aygıt dosyaları açılmaz. `/proc` dosyaları açılır ama kaydedilemez.
- `edit` yalnızca klavyeden çalışır: betik içinden ya da yönlendirmeyle çalışmaz.
- **Kaydetme `O_TRUNC` ile başlar:** disk doluysa kayıt yarım kalabilir ve
  diskteki eski içerik gider. Metin tamponda durur: başka bir pencere olmadığı
  için metni kısaltıp yeniden kaydetmek ya da `h` ile çıkıp yer açmak gerekir.
- Kalıcılık: Ctrl+S dosyayı RAM'deki dosya sistemine yazar; flash'a kayıt
  30 sn sonra kendiliğinden ya da `sync` ile olur (`docs/TERMFS.md` bölüm 5).
  O sırada sağ üstte beliren `[SYNC]` işareti başlığın 6 hücresini siler;
  sonraki tuşta başlık yeniden çizilir.
- Geri alma (undo), arama, kopyala/yapıştır, satır kaydırma (wrap) yok.
