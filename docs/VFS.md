# TermOS dosya katmanı: VFS, devfs, procfs (Aşama 8)

Kaynak: `stm32/src/vfs/` (C), `stm32/src/kernel/kmem.S` (assembly).
PC testleri: `stm32/tests/test_vfs.c` (`make test`).

## 1. Kavramlar

**"Her şey dosyadır."** Bir uygulama ekrana yazmak, LED yakmak ya da görev
listesini görmek için ayrı ayrı fonksiyon öğrenmez; hepsini aynı dört çağrıyla
yapar: `open`, `read`, `write`, `close`.

```
echo on > /dev/led_blue     →  open("/dev/led_blue") + write("on\n") + close
cat /proc/tasks             →  open("/proc/tasks") + read(...) + write(1, ...) + close
```

**fd (dosya tanımlayıcısı):** `open` küçük bir sayı döndürür (3, 4, ...). Bu,
çekirdekteki "açık dosya" kaydının o göreve özel numarasıdır. Kayıtta üç şey
durur: hangi dosya, kaçıncı bayttayız (konum), hangi kiple açıldı. Aynı dosya
iki kez açılırsa iki ayrı konum olur. Her görevin 8 fd'si vardır; 0, 1, 2
(giriş, çıkış, hata) açılışta `/dev/tty`'ye açıktır.

**VFS (sanal dosya sistemi):** `open("/proc/tasks")` çağrısını doğru dosya
sistemine yönlendiren ara katman. Her dosya sistemi aynı fonksiyon tablosunu
(`vfs_ops_t`: `lookup, read, write, truncate, readdir, stat`) doldurur; VFS
hangisinin kime ait olduğunu **mount tablosundan** bulur:

```
/dev   → devfs     /proc  → procfs     geri kalan → "/" (Aşama 9'da TermFS)
```

**ino:** Bir dosya sisteminin kendi dosyasına verdiği numara. VFS adı
(`"tasks"`) `lookup` ile numaraya çevirir, sonraki işlemler numarayla yapılır.

**Yol çözümleme:** Önce yol sadeleştirilir (`vfs_normalize`): göreli yol
görevin çalışma dizinine eklenir, `.` atılır, `..` bir üste çıkar, fazla `/`
silinir. `cd /dev` sonrası `../proc/./uptime` → `/proc/uptime`. Sonra en uzun
önekle eşleşen mount bulunur ve kalan adlar tek tek `lookup` edilir.

**devfs:** Dosyaları diskte değil, sürücülerde. `/dev/led_blue`'ya yazmak
`led_on()` çağırır; okumak LED'in durumunu metin olarak verir.

**procfs:** Dosyaları hiçbir yerde saklanmaz. `read` anında çekirdek tabloları
okunur, metin üretilir. `ps`, `top`, `free` ileride bu dosyaları okuyacak.

**Sabit bloklu ayırıcı (`kmem_alloc`):** `malloc` yok. 32 KB'lık havuz 64 adet
512 baytlık bloğa bölünmüştür; "bana bir blok ver / al geri" denir. Bloklar
eşit boyda olduğu için parçalanma olmaz, süre sabittir. Hangi bloğun dolu
olduğu 64 bitlik bir haritada tutulur; bu sayede aynı bloğun iki kez
bırakılması ve geçersiz adres reddedilir. İlk kullanıcısı procfs (metni
üretmek için geçici tampon).

## 2. Bir `read` çağrısının yolu

```
uygulama        sys_read(fd, buf, n)                  lib/syscall.S   (svc #6)
çekirdek girişi SVC_Handler → k_svc_enter → tablo     kernel/svc.S
denetim         k_sys_read: buf uygulamanın belleği mi vfs/sys_file.c (-E_FAULT)
VFS             vfs_read: fd geçerli mi, kip uygun mu vfs/vfs.c       (-E_BADF)
dosya sistemi   ops->read(ino, konum, buf, n)         devfs.c / procfs.c
sürücü          tty_read / led_get / k_tasks ...
```

Yol alan çağrılarda (`open`, `stat`, `chdir`) yol önce çekirdek yığınına
kopyalanır; her baytın adresi okunmadan önce denetlenir.

## 3. Dosyalar

| Yol | Okuma | Yazma |
|---|---|---|
| `/dev/tty` | klavye (satır disiplininden geçer, bekler) | ekran (ANSI) |
| `/dev/null` | hemen dosya sonu | yutar |
| `/dev/led_green`, `led_orange`, `led_red`, `led_blue` | `on\n` / `off\n` | `on`, `off`, `1`, `0` (başkası `-E_INVAL`) |
| `/proc/tasks` | görev tablosu: no, ad, durum, öncelik, yığın kullanımı | – (`-E_ROFS`) |
| `/proc/uptime` | `saniye.milisaniye` | – |
| `/proc/meminfo` | kmem blok sayıları, görev yığınları toplamı | – |

Aygıtlarda (`FS_TYPE_DEV`) konum tutulmaz, `lseek` `-E_INVAL` döner.

## 4. Hata kodları

`-E_NOENT` yok, `-E_NOTDIR` yolun ortası klasör değil, `-E_ISDIR` klasöre
yazma/okuma, `-E_BADF` kapalı fd ya da kipe aykırı işlem, `-E_MFILE` 8 fd dolu,
`-E_ROFS` salt okunur dosya sistemi, `-E_NAMETOOLONG` ad > 27 ya da yol > 127
karakter, `-E_FAULT` geçersiz işaretçi, `-E_INVAL` geçersiz argüman,
`-E_NOMEM` blok kalmadı.

## 5. Bu aşamada olmayanlar

- Dosya oluşturma/silme (`O_CREAT`, `mkdir`, `unlink`, `rename`) ve kök
  dosya sistemi Aşama 9'da TermFS ile geldi: `docs/TERMFS.md`. `/proc/fs` de orada.
- `/dev/accel` (sürücüsü yazılınca), `/dev/gfx` (Aşama 14).
- `sys_exit` görevin fd tablosunu sıfırlar; fonksiyonundan dönerek biten
  **ayrıcalıklı** görev (`k_task_exit`) sıfırlamaz, açtığını kendisi kapatmalıdır.
- VFS kilit kullanmaz: bir görevin tablosuna yalnızca o görev dokunur. Aynı
  aygıta iki görevin aynı anda yazması aygıtın kendi kilidine kalır (tty'de var).
- Komutlar (`ls`, `cat`, `echo >`, `cd`, `pwd`, ...) shell'dedir (`docs/SHELL.md`).

## Aşama 14 eki: aygıt açılış / kapanış kancaları ve `/dev/gfx`

`vfs_ops_t`'ye isteğe bağlı iki alan eklendi: `open(ino, task)` ve `close(ino, task)`.
`vfs_open`, fd'yi ayırmadan hemen önce `open`'ı çağırır; negatif dönerse dosya açılmaz
(fd tüketilmez). `vfs_close` ve `vfs_task_reset`, fd'yi bırakmadan önce `close`'u çağırır.
Şimdilik yalnızca devfs kullanıyor: `/dev/gfx` aynı anda tek kez açılabilir (`-E_BUSY`)
ve kapanınca ekran metin moduna döner. Aygıtın yazma / okuma kuralları: `docs/GFX.md`
bölüm 3.

