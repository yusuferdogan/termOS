# TermFS: kendi dosya sistemimiz (Aşama 9–10)

Kaynak: `stm32/src/fs/termfs.c` (taşınabilir C), `stm32/include/termfs.h`.
PC testleri: `stm32/tests/test_termfs.c` (`make test`).
Üst katman (yol çözümleme, fd'ler): `docs/VFS.md`.

## 1. Kavramlar

**Disk görüntüsü.** TermFS'in "diski" RAM'de 48 KB'lık düz bir bayt dizisidir
(kartta CCM RAM'in başı, `0x10000000`). Dosya sistemi bu diziye belirli bir
düzenle yazılmış sayılardan ibarettir. Diziyi bayt bayt başka bir yere
kopyalarsan aynı dosya sistemini elde edersin; flash kaydı (snapshot, bölüm 5)
tam olarak bunu yapar.

**Blok.** Görüntü 512 baytlık 96 bloğa bölünür. Dosyalar blok blok yer tutar:
1 baytlık dosya da 1 blok (512 bayt) harcar.

```
 blok 0     süper blok   "bu bir TermFS'tir": magic "TMFS", sürüm, sayılar
 blok 1     bitmap       her blok için 1 bit: 1 = dolu, 0 = boş
 blok 2–5   inode'lar    64 inode × 32 bayt
 blok 6–95  veri         dosya içerikleri ve klasör listeleri (90 blok ≈ 45 KB)
```

**Inode.** Bir dosyanın "kimlik kartı": türü, boyu ve içeriğinin **hangi
bloklarda** durduğu. Dosyanın adı inode'da **yoktur**.

```
 inode 5:  tür = dosya   boyut = 1300   bloklar = [17, 18, 31, 0, 0, ...]
           → içerik: blok 17'nin tamamı + blok 18'in tamamı + blok 31'in ilk 276 baytı
```

Bir inode en fazla 12 blok gösterebilir: en büyük dosya 12 × 512 = **6144 bayt**.

**Klasör.** İçeriği 32 baytlık girdilerden oluşan özel bir dosya; her girdi
`ad → inode numarası` eşlemesidir. Ad burada durur. `/home/a.txt` şöyle bulunur:

```
 kök klasör (inode 0) içinde "home" ara  → inode 4
 inode 4'ün içinde "a.txt" ara           → inode 9
 inode 9: boyut ve bloklar               → içerik
```

Her klasörün ilk iki girdisi `.` (kendisi) ve `..` (üst klasör). `mv` bir
dosyayı taşırken içeriğe dokunmaz: yalnızca klasör girdisini bir yerden silip
başka yere yazar; bu yüzden taşımak yer harcamaz.

**Bitmap.** "Boş blok hangisi?" sorusunun cevabı. Blok ayrılırken biti 1,
dosya silinirken 0 yapılır. Bitmap ile inode'ların gösterdiği bloklar birbirini
tutmazsa dosya sistemi bozuktur (iki dosya aynı bloğa yazar ya da blok kaybolur).

**fsck (`termfs_check`).** Görüntünün iç tutarlılığını denetleyen fonksiyon:
bitmap = gerçek kullanım, her blok tek inode'a ait, boyut blok sayısını tutuyor,
her inode tam bir klasör girdisinden gösteriliyor, `..` doğru yeri gösteriyor.
Testler her adımdan sonra bunu çağırır.

## 2. Kurallar ve sınırlar

| Konu | Değer |
|---|---|
| Blok / görüntü | 512 bayt × 96 = 48 KB; 90 veri bloğu |
| Inode | 64 (biri kök klasör) → en fazla 63 dosya + klasör |
| En büyük dosya | 6144 bayt (12 blok); fazlası `-E_FBIG` |
| Ad | en fazla 27 karakter; klasörde en fazla 190 girdi |
| Boş dosya | blok tutmaz, yalnızca inode ve klasör girdisi |
| Sonun ötesine yazma | aradaki boşluk sıfırla dolar (blokları ayrılır; "delik" yok) |
| Disk dolunca | sığan kadarı yazılır; hiç yazılamadıysa `-E_NOSPC` |
| Silme | dosya ya da **boş** klasör (`-E_NOTEMPTY`); açık dosya silinmez (`-E_BUSY`) |
| Taşıma | hedef varsa `-E_EXIST` (üzerine yazmaz); klasör kendi içine taşınamaz |
| Zaman damgası, hard link, izinler | yok |

Yarım kalan işlem iz bırakmaz: klasör bloğu ayrılamazsa yeni inode geri
verilir; yarım büyüyen dosyanın fazla blokları geri verilir.

## 3. VFS ile ilişki

TermFS, VFS'in kök dosya sistemidir (`vfs_mount_root`). `/dev` ve `/proc`
TermFS'te **boş klasörlerdir**; devfs ve procfs bunların üstüne mount edilir
(Unix'teki gibi). Bu yüzden `ls /` onları da gösterir. Mount noktaları
silinemez ve taşınamaz (`-E_BUSY`); iki dosya sistemi arasında `mv` olmaz
(`-E_XDEV`).

Kartta bütün dosya sistemi çağrıları tek bir kilidin (`fs_lock`,
`vfs/sys_file.c`) içinde çalışır: iki görev aynı anda blok ayırırsa bitmap
bozulurdu. Tek istisna aygıt dosyalarında okuma/yazma: klavyeyi bekleyen bir
`read`, kilidi tutup herkesi durdurmasın.

`cat /proc/fs` blok ve inode doluluğunu gösterir.

## 4. İlk açılış içeriği

```
/dev/  /proc/          mount noktaları
/etc/rc                açılış betiği (Aşama 11'de shell çalıştıracak)
/etc/motd              karşılama yazısı (demo açılışta basar)
/home/readme.txt
```

## 5. Kalıcılık: flash snapshot (Aşama 10)

Kaynak: `src/fs/snapshot.c` (taşınabilir mantık), `src/fs/persist.c` (kart
tarafı, otomatik kayıt görevi), `src/drivers/flash.S` (sürücü).
PC testleri: `tests/test_snapshot.c`.

**Fikir.** Dosya sistemi RAM'de yaşar; kalıcı olması için 48 KB'lık görüntünün
tamamı flash'a kopyalanır. Buna *snapshot* (anlık görüntü) diyoruz. Açılışta
flash'taki son snapshot RAM'e geri kopyalanır.

**Flash'ın iki kuralı** işi zorlaştırır:
1. Yazmak bitleri yalnızca 1'den 0'a çevirebilir. Bir baytı yeniden 0xFF
   yapmanın tek yolu **128 KB'lık sektörün tamamını silmektir**.
2. Silme ~1–2 saniye sürer ve bu sırada flash okunamaz. Kod da flash'ta
   olduğu için işlemci bekler: **bütün sistem silme bitene kadar durur**
   (görüntü FPGA'da üretildiği için ekran bozulmaz). Her sektör ~10 bin kez
   silinebilir.

**İki yuva.** Tek yuva olsaydı, eski kaydı silip yenisini yazarken elektrik
kesilirse elde hiçbir şey kalmazdı. Bu yüzden iki sektör kullanılır (10:
`0x080C0000`, 11: `0x080E0000`) ve yeni kayıt **her zaman eski olanın üstüne**
yazılır; en yeni sağlam kayda dokunulmaz.

```
 yuva düzeni:   ofset 0   başlık {magic "TSNP", sıra no, uzunluk, CRC32}
                ofset 16  görüntü (49152 bayt)

 sync adımları: 1. eski yuvayı sil
                2. görüntüyü yaz
                3. geri oku, RAM'dekiyle karşılaştır
                4. başlığı yaz  ← kayıt ancak bu anda geçerli olur
                5. başlığı geri oku, denetle
```

**CRC32** görüntünün 32 bitlik "parmak izi"dir: tek bit değişse bile farklı
çıkar. Başlık en son yazıldığı ve CRC'yi taşıdığı için yarım kalmış bir yuvada
ya başlık yoktur ya da CRC tutmaz; açılışta geçersiz sayılır.

**Açılış.** İki yuvanın başlığı ve CRC'si denetlenir, sıra numarası büyük olan
yüklenir. Ardından `termfs_check()` çalışır; CRC'si doğru ama içi tutarsız bir
görüntü reddedilir ve öteki yuvaya bakılır. İkisi de geçersizse dosya sistemi
formatlanır ve ilk açılış dosyaları oluşturulur.

**Ne zaman kaydedilir.**
- `sync` komutu (`sys_sync`): hemen.
- Kendiliğinden: görüntü değiştiyse ve son değişiklikten beri 30 saniye
  geçtiyse (`sync` görevi saniyede bir bakar). Bekleme, art arda yazmalarda
  flash'ı her seferinde silmemek içindir.
- Görüntünün CRC'si son kayıtla aynıysa hiçbir şey yazılmaz. Silinen bloklar
  sıfırlandığı için bir dosyayı oluşturup silmek görüntüyü bayt bayt eski
  haline getirir; açılıştaki ktest bu yüzden flash'a yazdırmaz.

**Kayıt sırasında** ekranın sağ üst köşesinde `[SYNC]` görünür ve turuncu LED
yanar. Ayrı bir durum satırı olmadığı için işaret konsolun ilk satırının son 6
hücresine yazılır ve sonra boşlukla silinir. Süre `cat /proc/fs` çıktısında
(`son kayit ... ms`), işlemcinin çevrim sayacıyla ölçülür. Silme sırasında
SysTick kesmeleri kaçtığı için `uptime` her kayıtta ~1–2 s geri kalır.

**Koruma.** `flash.S` yalnızca sektör 10 ve 11'i siler, yalnızca
`0x080C0000–0x080FFFFF` aralığına yazar; başka bir sektör ya da adres
istenirse hiçbir yazmaca dokunmadan `-1` döner. Program kodu sektör 0–9'dadır.

**Ölçüm (kartta, 2026-12-02).** Bir kayıt (silme + 48 KB yazma + doğrulama)
1226 ms ve 1156 ms sürdü. Reset sonrası RAM görüntüsü flash'taki son kayıtla
bayt bayt aynı çıktı; değişiklik olmayan açılışta flash'a yazılmadı.

**Bilinen sınırlar.**
- Sıra numarası CRC'ye dahil değil: başlıktaki sıra sözcüğü bozulursa kayıt
  yine geçerli görünür (içerik doğrudur, yalnızca "hangisi yeni" kararı
  yanılabilir).
- 30 saniyelik pencerede reset atılırsa son değişiklikler gider (`sync` ile
  önlenir).
- Her kayıt 48 KB'ın tamamını yazar; yalnızca değişen blokları yazma yok.

## 6. Olmayanlar

- `fsck` yalnızca bulur, onarmaz.
- Zaman damgası, hard link, izinler yok.
