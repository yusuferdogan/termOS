# TermFS: kendi dosya sistemimiz (Aşama 9)

Kaynak: `stm32/src/fs/termfs.c` (taşınabilir C), `stm32/include/termfs.h`.
PC testleri: `stm32/tests/test_termfs.c` (`make test`).
Üst katman (yol çözümleme, fd'ler): `docs/VFS.md`.

## 1. Kavramlar

**Disk görüntüsü.** TermFS'in "diski" RAM'de 48 KB'lık düz bir bayt dizisidir
(kartta CCM RAM'in başı, `0x10000000`). Dosya sistemi bu diziye belirli bir
düzenle yazılmış sayılardan ibarettir. Diziyi bayt bayt başka bir yere
kopyalarsan aynı dosya sistemini elde edersin; Aşama 10'daki flash kaydı
(snapshot) tam olarak bunu yapacak.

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

## 5. Bu aşamada olmayanlar

- **Kalıcılık.** Görüntü her açılışta baştan formatlanır; reset atınca
  dosyalar gider. Flash snapshot, `sync` ve bozuk kayıttan kurtulma Aşama 10'da.
  `termfs_generation()` (her değişiklikte artan sayaç) o aşamanın "kirli mi?"
  sorusu için şimdiden var.
- **Güç kesintisine dayanıklılık.** İşlemler RAM'de olduğu için yarım kalmış
  bir yazma kalıcı zarar vermez; asıl mesele snapshot'ın yarım yazılmasıdır (Aşama 10).
- `fsck` yalnızca bulur, onarmaz.
