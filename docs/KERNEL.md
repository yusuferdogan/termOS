# TermOS çekirdeği

Çekirdeğin tamamı ARM Thumb-2 assembly ile yazılmıştır (`stm32/src/kernel/*.S`).
Bu belge, bir görevden diğerine nasıl geçildiğini (bağlam değişimi) ve
zamanlayıcının kurallarını anlatır.

| Dosya | İçerik |
|---|---|
| `task.S` | görev tablosu, `os_task_create`, `os_start`, yığın ölçümü |
| `sched.S` | `SysTick_Handler`, `k_sched_pick`, `PendSV_Handler` |
| `time.S` | `os_sleep`, `os_yield`, `os_uptime_ms` |
| `sync.S` | mutex, sayan semafor, mesaj kuyruğu |
| `svc.S` | sistem çağrısı girişi (`SVC_Handler`, `k_svc_enter`), çağrı tablosu, işaretçi denetimi |
| `ktest_regs.S` | bağlam değişimi öz-testi (yazmaç bütünlüğü) |

C prototipleri `include/kernel.h`, iki dilin paylaştığı sabitler ve yapı
ofsetleri `include/kernel_layout.h` dosyasındadır.

## 1. Görev nedir

Bir görev = bir fonksiyon + o fonksiyona ait bir yığın + çekirdekteki 32 baytlık
kaydı (TCB).

İşlemci tek olduğu için aynı anda yalnızca bir görev çalışır. Çalışmayan bir
görevin bütün yazmaçları **kendi yığınında** saklıdır; TCB yalnızca o yığının
tepesinin adresini tutar. "Görev değiştirmek" şu demektir: çalışanın
yazmaçlarını onun yığınına koy, sıradakinin yazmaçlarını onun yığınından al.

```
 TCB (32 bayt)                      görevin yığını (CCM RAM)
┌──────────────────────┐   yüksek ┌──────────────────────┐ ← yığın tepesi
│ sp  ─────────────────┼────┐     │ görevin kendi verisi │
│ durum, öncelik, no   │    │     │ (yerel değişkenler,  │
│ kalan dilim          │    │     │  dönüş adresleri)    │
│ uyanma sayacı        │    │     ├──────────────────────┤
│ beklenen nesne       │    │     │ kayıtlı yazmaçlar    │  görev çalışmıyorken
│ uyanma nedeni        │    └────►│ (bkz. bölüm 2)       │  burada durur
│ yığın tabanı, boyutu │          ├──────────────────────┤
│ ad                   │          │ kullanılmamış alan   │
└──────────────────────┘          │ 0xA5A5A5A5 ile dolu  │
                                  ├──────────────────────┤
                           düşük  │ kanarya 0xDEADC0DE   │ ← yığın tabanı
                                  └──────────────────────┘
```

En fazla 8 görev vardır (yuva 0 her zaman "boşta" görevidir). Yığınlar statik
dizilerdir; `malloc` yoktur.

## 2. Bağlam değişimi: kim neyi saklar

Yazmaçlar iki grupta saklanır. İlk grubu **işlemcinin kendisi**, kesmeye
girerken otomatik olarak görevin yığınına koyar. Kalanını `PendSV_Handler`
elle koyar.

```
 görevin yığını, görev çalışmıyorken:

 yüksek adres
 ┌───────────────┐
 │ xPSR          │ ┐
 │ PC            │ │  DONANIM ÇERÇEVESİ (32 bayt)
 │ LR            │ │  İşlemci kesmeye girerken kendisi yazar,
 │ R12           │ │  kesmeden dönerken kendisi geri yükler.
 │ R3            │ │
 │ R2            │ │
 │ R1            │ │
 │ R0            │ ┘
 ├───────────────┤
 │ (S16 … S31)   │    yalnızca görev FPU kullandıysa (64 bayt), PendSV yazar
 ├───────────────┤
 │ EXC_RETURN    │ ┐
 │ R11           │ │  YAZILIM ÇERÇEVESİ (40 bayt)
 │ …             │ │  PendSV_Handler yazar ve geri yükler.
 │ R4            │ │
 │ CONTROL       │ ┘  bit 0 = 1: görev ayrıcalıksız (Aşama 7, bölüm 7)
 └───────────────┘ ← TCB.sp
 düşük adres
```

Neden bu ayrım: ARM çağrı kuralına (AAPCS) göre R0–R3 ve R12 "çağıranın
sakladığı" yazmaçlardır; işlemci, kesme işleyicisi sıradan bir C fonksiyonu
olabilsin diye bunları kendisi saklar. R4–R11 "çağrılanın sakladığı"
yazmaçlardır; kesme işleyicisi bunlara dokunmayacağı için işlemci saklamaz. Ama
biz kesmeden **başka bir göreve** döneceğimiz için onları da saklamak zorundayız.

`EXC_RETURN`, kesmeye girildiğinde LR'ye konan özel bir değerdir; "dönüşte
hangi yığını kullan, yığında FPU çerçevesi var mı" bilgisini taşır. Her görev
kendi değerini sakladığı için FPU kullanan ve kullanmayan görevler karışmaz.

### PendSV_Handler, satır satır

```asm
PendSV_Handler:
    cpsid   i                    @ görev tablosu değişirken başka kesme girmesin

    mrs     r0, psp              @ r0 = çalışan görevin yığın işaretçisi.
                                 @ (Kesmeler ayrı bir yığın, MSP, kullanır;
                                 @  görevinki PSP'dir ve elle okunur.)
    tst     lr, #0x10            @ EXC_RETURN bit 4 = 0 ise görev FPU kullanmış
    it      eq
    vstmdbeq r0!, {s16-s31}      @ o zaman FPU'nun işlemcinin saklamadığı yarısını yaz
    mrs     r3, control          @ bit 0: bu görev ayrıcalıksız mı
    stmdb   r0!, {r3-r11, lr}    @ CONTROL, R4-R11 ve EXC_RETURN'ü yaz; r0 aşağı iner

    ldr     r1, =k_current
    ldr     r2, [r1]             @ r2 = çalışan görevin TCB'si
    str     r0, [r2, #TCB_SP]    @ yığının yeni tepesini TCB'ye kaydet
                                 @ --- bu noktada eski görev tamamen "donduruldu" ---

    (yığın denetimi: kanarya bozulduysa görev durdurulur)

    bl      k_sched_pick         @ r0 = sıradaki görevin TCB'si
    ldr     r1, =k_current
    str     r0, [r1]             @ artık "çalışan görev" o

    ldr     r0, [r0, #TCB_SP]    @ r0 = yeni görevin kayıtlı yığın tepesi
    ldmia   r0!, {r3-r11, lr}    @ onun CONTROL'ü, R4-R11'i ve EXC_RETURN'ü
    (CONTROL'ün yalnızca bit 0'ı r3'ten alınıp yazılır: dönüşte thread modu
     bu görevin ayrıcalığıyla çalışır)
    tst     lr, #0x10
    it      eq
    vldmiaeq r0!, {s16-s31}      @ o FPU kullanıyorduysa S16-S31'i de
    msr     psp, r0              @ PSP artık onun donanım çerçevesini gösteriyor

    cpsie   i
    bx      lr                   @ kesmeden dön: işlemci R0-R3, R12, LR, PC ve
                                 @ xPSR'yi PSP'den kendisi yükler ve yeni görev
                                 @ kaldığı komuttan devam eder
```

İşin püf noktası son satır: `bx lr` normal bir fonksiyon dönüşü değildir.
LR'deki değer `EXC_RETURN` olduğu için işlemci "kesmeden dönüş" yapar ve PC'yi
yığından alır. PSP'yi başka bir görevin yığınına çevirdiğimiz için **girdiğimiz
görevden farklı bir göreve** döneriz.

### Neden PendSV

Bağlam değişimi doğrudan SysTick kesmesinde yapılsaydı ve SysTick başka bir
kesmeyi bölmüş olsaydı, o kesmenin ortasında görev değiştirmiş olurduk.
PendSV en düşük öncelikli istisnadır: "beklemeye alınır" ve ancak başka hiçbir
kesme çalışmıyorken girer. Görev değiştirmek isteyen her yer (SysTick,
`os_sleep`, mutex bırakma …) yalnızca PendSV'yi beklemeye alır.

### İlk görevin başlatılması

Yeni oluşturulan bir görev hiç çalışmamıştır, yığınında kayıt yoktur.
`os_task_create` yığına **sahte bir kayıt** yazar: PC = giriş fonksiyonu,
R0 = argüman, LR = `k_task_exit` (fonksiyon dönerse görev buraya düşer ve
yuvası boşalır; kullanıcı görevinde `sys_exit`), CONTROL = ayrıcalık biti, xPSR = yalnızca Thumb biti, EXC_RETURN = 0xFFFFFFFD (thread
modu, PSP, FPU yok). PendSV bu kaydı ilk kez "geri yüklediğinde" görev giriş
fonksiyonunun başından başlar; PendSV açısından yeni görevle daha önce çalışmış
görev arasında fark yoktur.

İstisna, sistemin açılışıdır: `os_start` çağrıldığında henüz "çalışan görev"
yoktur, yani kaydedilecek bağlam da yoktur. Bu yüzden `os_start` PendSV'yi
kullanmaz; ilk görevin sahte kaydını elle açar:

```asm
os_start:
    cpsid   i
    ldr     r0, =_estack
    msr     msp, r0              @ main'e dönülmeyecek; MSP baştan başlasın
                                 @ (bundan sonra yalnızca kesmeler kullanır)
    bl      k_sched_pick         @ en öncelikli hazır görev
    ...
    ldr     r0, [r0, #TCB_SP]
    ldr     r6, [r0, #0]         @ ilk görevin ayrıcalık biti (çerçevedeki CONTROL)
    adds    r0, r0, #40          @ yazılım çerçevesini atla (R4-R11 zaten 0)
    msr     psp, r0              @ PSP = donanım çerçevesi
    movs    r0, #2
    msr     control, r0          @ thread modu artık PSP kullanır
    isb
    (SysTick'i çalıştır)
    pop     {r0-r3, r12, lr}     @ donanım çerçevesini elle aç: R0 = argüman
    pop     {r4, r5}             @ r4 = PC (giriş), r5 = xPSR
    orr     r4, r4, #1           @ Thumb biti
    orr     r6, r6, #2
    cpsie   i
    msr     control, r6          @ en son: ilk görev kullanıcı göreviyse ayrıcalığı bırak
    isb
    bx      r4                   @ ilk görev başladı
```

## 3. Zamanlayıcı kuralları

- **Öncelik:** 0 (boşta) … 3 (yüksek). Her zaman, hazır görevler içinde
  önceliği en yüksek olan çalışır. Yüksek öncelikli bir görev hazır olduğu anda
  (uyandı, kilit açıldı, oluşturuldu) çalışan görevin yerini alır.
- **Aynı öncelikte sıra (round-robin):** her görev 10 ms'lik bir zaman dilimi
  alır. Dilimi bitince, aynı öncelikte hazır bekleyen bir sonraki göreve
  geçilir. Dilimi yüksek öncelikli bir görev tarafından kesilen görev, sırası
  gelince kalan dilimiyle devam eder.
- **Tick:** SysTick saniyede 1000 kez kesme üretir. Her tick'te uyuyan ve
  süreli bekleyen görevlerin sayaçları bir azaltılır, çalışan görevin dilimi
  bir azaltılır.
- **Boşta görevi:** hiçbir görev hazır değilse çalışır ve `WFI` ile işlemciyi
  bir sonraki kesmeye kadar uyutur.

Görev durumları:

```
              os_task_create
                    │
                    ▼
   ┌──────────── HAZIR ◄───────────────────────────┐
   │   (çalışan görev de "hazır" sayılır)          │
   │                │                              │
   │ os_sleep       │ kilit/semafor/kuyruk         │ süre doldu ya da
   ▼                ▼ alınamadı                    │ nesne serbest kaldı
 UYUYOR          BEKLİYOR ─────────────────────────┘
   │                                               ▲
   └───────────────────────────────────────────────┘
        fonksiyon dönerse → yuva BOŞ      yığın taşarsa → TAŞTI (durdurulur)
```

## 4. Kilitler ve bekleme

Üç nesne de aynı mekanizmayı kullanır: kaynağı alamayan görev BEKLİYOR durumuna
geçer ve TCB'sine beklediği nesnenin **adresi** yazılır. Nesne serbest kalınca
o adresi bekleyen bütün görevler HAZIR yapılır; her biri uyanınca koşulu
yeniden dener, biri alır, diğerleri tekrar bekler. Ayrı bekleme listesi
tutulmaz; en fazla 8 görev olduğu için tabloyu taramak yeterlidir.

| Nesne | Ne işe yarar | Fonksiyonlar |
|---|---|---|
| Mutex | Bir kaynağı aynı anda tek görev kullansın (ör. SPI/GPU) | `os_mutex_lock`, `_trylock`, `_unlock` |
| Semafor | Sayaçlı izin; "bir olay oldu" bildirimi | `os_sem_init`, `os_sem_wait`, `os_sem_post` |
| Kuyruk | Görevler arası 32 bitlik mesajlar, giriş sırasıyla | `os_queue_init`, `os_queue_send`, `os_queue_recv` |

Bekleme süresi: `OS_NO_WAIT` (hemen dön), `OS_WAIT_FOREVER` ya da milisaniye.
`os_sem_post` ve `OS_NO_WAIT` ile kuyruk fonksiyonları kesme içinden
çağrılabilir (Aşama 6'da klavye kesmesi bunu kullanacak).

Sınırlamalar: mutex iç içe kilitlenemez (aynı görev iki kez alırsa kilitlenir),
öncelik mirası yoktur. Kritik bölgeler kesmeler kapatılarak korunur ve birkaç
komut uzunluğundadır.

## 5. Yığın koruması

- Her yığının en altındaki sözcük kanaryadır. PendSV, görevi durdururken
  kanaryaya ve yığın işaretçisinin sınırın üstünde olup olmadığına bakar;
  bozuksa görevi TAŞTI durumuna alır ve numarasını `k_stack_fault`'a yazar.
  Bu bir **tespit**tir, önleme değildir: taşma olduğunda komşu bellek çoktan
  bozulmuş olabilir. (MPU ile gerçek koruma opsiyoneldir.)
- `os_task_stack_used`, doldurma deseninin nereye kadar bozulduğuna bakarak
  görevin şimdiye kadarki en yüksek yığın kullanımını ölçer.

## 6. Öz-test (ktest)

Assembly kodu PC'de çalıştırılamadığı için testler kartta, gerçek
zamanlayıcıyla çalışır (`src/apps/ktest.c`, `src/kernel/ktest_regs.S`).
Sonuçlar ekrana yazılır ve `ktest_result[]` dizisinde durur.

| Test | Neyi sınar |
|---|---|
| uyku | `os_sleep(50)` 49–55 ms sürüyor |
| mutex | kilitliyken ikinci görev bekliyor; bırakılınca hemen ona geçiliyor; sahibi olmayan bırakamıyor |
| semafor | sayaç, üst sınır, zaman aşımı süresi, bekleyeni uyandırma |
| mesaj kuyruğu | sıra korunuyor; dolu ve boş durumlar; iki yönde bekletme; zaman aşımı |
| bağlam | iki görev R4–R11 ve S16–S31'e farklı desenler koyup 20.000'er kez yer değiştiriyor; hiçbir yazmaç bozulmuyor |
| zaman dilimi | hiç uyumayan iki eşit öncelikli görev işlemciyi yaklaşık eşit paylaşıyor |
| klavye çevirisi | scancode dizisi → karakter (Shift, Ctrl, Caps Lock, oklar) |
| PC'den tuş kutusu | `kbd_inject` kutusu yoklanıyor, sayaç sarması, bozuk sayaç |
| sistem çağrısı | `svc` ile getpid/uptime/sleep/yield; geçersiz numara `-E_NOSYS`; çağırandaki ayrıcalık korunuyor; işaretçi denetimi sınırları |
| ayrıcalıksız görev | CONTROL bit 0 = 1; kendini yükseltemiyor; `svc`'den ve uykudan sonra yine ayrıcalıksız; `cpsid i` etkisiz; fonksiyon dönünce `sys_exit` |
| konsol (tty) | `sys_write`/`sys_read` argüman denetimleri; kutuya konan tuşlar satır disiplininden geçip `sys_read`'den çıkıyor; ham kip |
| bellek ayırıcı | 64 bloğun hepsi alınıyor, üst üste binmiyor; dolu havuzda 0; çift bırakma, hizasız ve havuz dışı adres reddediliyor; en düşük numaralı boş blok veriliyor |
| dosya sistemi (VFS) | gerçek `/dev` ve `/proc` üzerinde `svc` yolundan: `/proc/uptime` saati tutuyor, `/proc/tasks` görev adlarını içeriyor, `/dev/led_blue` LED'i gerçekten değiştiriyor, hata kodları, işaretçi denetimi, `chdir`/göreli yol, `readdir`, fd tablosunun dolması |
| TermFS | kartta, gerçek görüntü üzerinde: açılış dosyaları, klasör + blok sınırını aşan dosya, ekleme, taşıma, açık dosyanın ve mount noktasının silinememesi, işaretçi denetimi; sonunda disk başladığı duruma dönüyor ve `termfs_check()` temiz |
| flash korumaları | `flash_erase_sector` ve `flash_write` izin verilmeyen sektör, adres, hizasız ve taşan istekleri reddediyor, kod yerinde duruyor; çevrim sayacı ilerliyor. Flash'a **yazmaz** (her açılışta sektörü yıpratmamak için) |
| süreli bekleme, CPU | `sys_poll`: geçersiz fd, tty dışı aygıt beklemiyor, tuş yokken 30 ms sonra 0 dönüyor; `k_task_ticks`: uyurken zaman idle'a, meşgul beklerken çağıran göreve yazılıyor. Panik ekranı ve `reboot` burada **sınanmaz** (ikisi de sistemi durdurur) |
| grafik (/dev/gfx) | `/dev/gfx` ikinci kez açılamıyor, metin komutu içeren paket reddediliyor; SWAP gönderilince FPGA "SWAP bekliyor" diyor ve en geç 20 ms içinde gerçekleştiriyor. FPGA'da Aşama 14 öncesi tasarım yüklüyse **FAIL** verir (o tasarım bu komutları tanımaz). Ekran metin modunda kalır |

Testlerin gerçekten hata yakaladığı, çekirdeğe kasıtlı hata konarak denendi
(ayrıntı: `docs/PROMPT_LOG.md` [011]).

## 7. Ayrıcalık ve sistem çağrıları (Aşama 7)

İki tür görev vardır. **Çekirdek görevleri** (klavye, init, boşta) ayrıcalıklı
çalışır ve çekirdek fonksiyonlarını doğrudan çağırır. **Kullanıcı görevleri**
(`os_task_create`'e `prio | OS_TASK_USER` verilir) ayrıcalıksız çalışır:
kesmeleri kapatamaz, sistem yazmaçlarına yazamaz, çekirdeğe yalnızca `svc` ile
girer. Ayrıcalık, CONTROL yazmacının bit 0'ıdır ve görev başınadır (PendSV saklar).

```
 görev (ayrıcalıksız)       sys_write:  svc #7 ; bx lr          (lib/syscall.S)
      │  işlemci R0-R3, R12, LR, PC, xPSR'yi görevin yığınına yazar
      ▼
 SVC_Handler (kesme modu)   numarayı okur: kayıtlı PC'nin 2 bayt gerisindeki
      │                     komutun alt baytı. Geçersizse R0 = -E_NOSYS, dön.
      │                     Geçerliyse: görevi ayrıcalıklı yapar,
      │                     kayıtlı R12 = dönüş adresi | eski ayrıcalık biti,
      │                     kayıtlı PC  = k_svc_enter
      ▼
 k_svc_enter (thread modu, ayrıcalıklı, görevin KENDİ yığınında)
      │                     tablo[numara]'yı çağırır (R0-R3 = argümanlar),
      │                     sonuç R0'da; ayrıcalığı eski haline getirir
      ▼
 görev (ayrıcalıksız)       svc'den sonraki komut: bx lr
```

**Neden iş `SVC_Handler`'ın içinde yapılmıyor ("sıçrama tahtası"):** `sys_read`
tuş beklerken görevi uyutmak zorundadır. Çekirdeğin uyutma yolu PendSV'dir ve
PendSV en düşük öncelikli istisna olduğu için başka bir istisna işleyicisinin
içindeyken giremez. Çağrı thread modunda çalışınca `os_sleep`, semafor ve kuyruk
kodu hiç değişmeden kullanılır; uyuyan görev "çekirdek fonksiyonunun içinde,
ayrıcalıklı" olarak dondurulur, o sırada başka bir görev ayrıcalıksız çalışabilir.

**R12 neden kullanılıyor:** AAPCS'e göre R12 fonksiyon çağrıları arasında
korunmaz; sarmalayıcı (`sys_write`) bir fonksiyon olduğu için R12 boştur.
Dönüş adresinin bit 0'ı yığında hep 0 olduğundan eski ayrıcalık biti oraya
sığar. Böylece ayrıcalıklı bir görev de (ör. ktest) `svc` kullanabilir ve
dönüşte ayrıcalıklı kalır.

**İşaretçi denetimi:** `k_user_range_ok(adres, boy, yazılacak mı)` tamponun RAM
ya da CCM'nin (yalnızca okunacaksa flash'ın da) tamamen içinde olduğuna bakar;
değilse çağrı `-E_FAULT` döner.

**Sınır:** MPU kullanılmıyor. Ayrıcalıksız görev çekirdeğin RAM'ini ve çevre
birimlerini yine de okuyup yazabilir, `k_svc_enter`'a doğrudan atlayabilir (bu
ona ayrıcalık kazandırmaz). Korunan şey kesme maskeleri ve sistem yazmaçlarıdır.
Ayrıcalıksız görev bir hataya düşerse (ör. sistem yazmacına yazarsa) şimdilik
dört LED yanar ve sistem durur.

Çağrı tablosu ve numaralar: `CLAUDE.md` bölüm 2.3.1, `kernel_layout.h` (`SYSNO_*`).

## 7.1 Hata istisnaları ve CPU sayacı (Aşama 13)

HardFault ve benzerleri `kernel/panic.S`'ye gider: yazmaç dökümü, mavi panik
ekranı, sistem durur. Görev başına CPU süresi `k_task_ticks` dizisinde tutulur
(SysTick her tick'te çalışan görevin hanesini artırır). Ayrıntı ve kavramlar:
`docs/PANIC.md`.

## 8. Bu aşamada olmayanlar

- **Sabit bloklu bellek ayırıcı (`kmem_alloc`):** Aşama 8'de yazıldı
  (`kernel/kmem.S`; anlatımı `docs/VFS.md` bölüm 1).
- **Panik ekranı:** beklenmeyen istisnada şimdilik dört LED birden yanar
  (Aşama 13).
