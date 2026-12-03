# AI_REPORT.md — Yapay zeka kullanım raporu

Bu rapor, TermOS'un geliştirilmesinde üretken yapay zekanın (YZ) nasıl kullanıldığını,
neyin işe yaradığını ve nerede yanıldığını özetler. Kaynakları: `docs/PROMPT_LOG.md`
(açıklamalı günlük, kayıt numaraları köşeli parantezle verilir) ve
`docs/prompt_log_raw.md` (kullanıcının her prompt'u, hook ile otomatik kaydedildi).

## 1. Özet

| | |
|---|---|
| Araç | Claude Code (komut satırı ajanı); hazırlık aşamasında sohbet arayüzü |
| Süre | 2026-11-17 – 2026-12-02 |
| Kullanıcı prompt'u | 94 (ham kayıt) |
| Açıklamalı kayıt | 27 ([000]–[026]) |
| Sonuç | 16 aşamanın (0–15) hepsi tamamlandı; Aşama 6'nın gerçek klavyeli denemesi eksik |
| Kod | ~2 200 satır Verilog, ~4 100 satır assembly, ~7 200 satır C; ayrıca ~8 400 satır test |
| Kodu kim yazdı | Tamamını YZ. Kullanıcı: gereksinimler, kararların onayı, donanım kurulumu, monitördeki her gözlem |

## 2. Çalışma yöntemi

1. **Anayasa dosyası (`CLAUDE.md`).** Mimari, protokol tablosu, bellek düzeni, kodlama
   kuralları ve yol haritası tek dosyada tutuldu ve her oturumda YZ'ye otomatik verildi.
   Her aşamanın kararları aşama bitince bu dosyaya işlendi. Etkisi ölçülebilir: ilk
   aşamalarda prompt'lar paragraf uzunluğundaydı, son aşamalarda "aşama 14 planla uygula"
   yetti, çünkü ne yapılacağı dosyada bayt düzeyinde yazılıydı [016][018][021].
2. **Önce plan, sonra kod.** YZ kararları numaralı ve önerili sundu; kullanıcı çoğu
   zaman tek cümleyle onayladı ("hepsi önerdiğin gibi") [008][009][011].
3. **Aşama aşama, her aşama sınanabilir.** 16 aşama; her birinin bitiş ölçütü baştan
   yazılıydı (ör. "monitörde okunur yazı", "reset sonrası dosyalar duruyor").
4. **Doğrulama katmanları.** Verilog için kendini kontrol eden testbench'ler; taşınabilir
   C için PC'de birim testleri; assembly için kartta çalışan `ktest`; kart üzerinde
   ST-LINK ile bellekten ölçüm; en sonda kullanıcının monitör gözlemi.
5. **"Donanımda çalıştığını iddia etme" kuralı.** YZ monitörü ve LED'leri göremez. Her
   donanım adımında YZ neye bakılacağını yazdı, sonucu kullanıcı bildirdi; günlükte
   "YZ ölçtü" ile "kullanıcı gördü" ayrı tutuldu.
6. **İki katmanlı günlük.** Ham prompt'lar bir hook ile otomatik kaydedildi (elle
   düzenlenmedi); açıklamalı günlüğü YZ tuttu ve başarısızlıkları da yazdı.

## 3. İşe yarayan teknikler

- **Mutasyon testi ("testlerin geçtiğini söyleme, düştüğünü göster").** YZ, tasarıma
  kasıtlı hatalar koyup testlerin bunları yakalayıp yakalamadığına baktı. Her seferinde
  gerçek test boşlukları çıktı: aynı SPI çerçevesinde art arda komut [009], PS/2 veri
  örnekleme kenarı [012], yol uzunluğu sınırında bir-eksik hatası [015], editörde
  "değişti" işareti [019], `top`'ta yuva yeniden kullanımı [020]. Kodun kendisi çoğu
  zaman doğruydu; eksik olan testlerdi.
- **YZ'nin karta doğrudan erişmesi.** ST-LINK/OpenOCD ile YZ; `ktest` sonuçlarını, yığın
  kullanımını, sayaçları ve dosya sistemi görüntüsünü kendisi okudu. Zamanlayıcının adil
  olmadığı böyle bulundu (iki meşgul görevin sayaçları 57 M'ye 38 M), oysa test geçiyordu
  [011]. Kullanıcıya yalnızca YZ'nin göremediği şey soruldu.
- **Bağımsız referans modeller.** Testler, sınanan kodun sonucunu kopyalamak yerine
  başka bir yoldan hesapladı: rasterizer çarpmasız çalışır, testi çarpmayla hesaplar;
  küpün arka yüz elemesi 2B çapraz çarpımla yapılır, testi 3B normal vektörüyle [021].
- **Donanım yokken görmek.** Simülasyondaki VGA çıkışı PNG'ye döküldü
  (`docs/img/stage2_boot.png`, `stage3_spi.png`, `stage14_gfx.png`); YZ ekrandaki taşan
  bir sözcüğü böyle fark etti [008].
- **Kısıtı söyleyip çözümü açık bırakmak.** "PS/2 klavyem yok, terminalden gönderemez
  miyiz?" sorusu `termkey.py`'ı doğurdu: ST-LINK üzerinden RAM'deki bir kutuya tuş yazan
  araç. Planda yoktu, sonraki bütün aşamaların denenmesini mümkün kıldı [013].
- **Kanıt olarak ham gözlem.** Kullanıcının yorum katmadan yazdıkları ("7654 3210
  yazıyor", "yanında nCONFIG yazıyor") ve kartın fotoğrafı, yanlış şema sorununu iki
  turda çözdü [007]. Aşama 14'te monitörün telefon videosu, "titreme" şikayetinin hata
  değil çözünürlük sınırı olduğunu gösterdi [021].

## 4. YZ'nin hataları

Günlükte kayıtlı hatalardan seçilenler; ciddiyet sırasıyla.

| # | Hata | Nasıl ortaya çıktı | Ders |
|---|---|---|---|
| 1 | **Yanlış kartın şeması.** Kullanıcının verdiği PDF "bu kartın şeması" kabul edildi; pinlerin neredeyse tamamı yanlıştı ve ilk yüklemede tasarım 6 yanlış bacağı sürdü (zarar olmadı, şans) [005][007] | Monitörde görüntü yoktu; kullanıcı kart üstü baskıyı okudu | Verilen belgeyi gerçek nesneyle karşılaştıran bir soru sormadan kullanma. `CLAUDE.md`'ye "pin kuralı" eklendi |
| 2 | **Yanlış FAIL yorumu.** `ktest` 17, eski FPGA tasarımıyla FAIL verince YZ "beklenen sonuç" dedi; oysa test yanlış yazılmıştı ve yeni tasarımla da FAIL verdi [021] | Kullanıcı gerçek donanımda gördü | Beklentiye uyan bir sonuç da sorgulanmalı; testin "geçmesi gereken" durumu da denenmeli |
| 3 | **Sahte "hepsi yakalandı".** Mutasyon betiği 22/22 dedi, ama testin değiştirilmemiş hali de FAIL veriyordu; her mutant "yakalanmış" göründü [017] | YZ sonradan fark etti | Mutasyon turundan önce temiz halin PASS verdiğini doğrula |
| 4 | **Geçen ama sınamayan testler.** "Zaman dilimi" testi, dilim tamamen kapatılınca da geçiyordu; zamanlayıcı adil değildi [011] | Bellekten okunan sayaçlar | Test eşiği gevşekse test bir şey söylemez |
| 5 | **Doğrulanmamış varsayımlar.** "FPGA kartı USB'den besleniyor" [010]; kablonun nerede olduğu denetlenmeden yükleme denemesi [014][016][020][021] | Kullanıcı düzeltti / araç hata verdi | Tek USB kablosu bilinen bir kısıttı; YZ her yüklemeden önce denetlemeliydi |
| 6 | **Araç tuzakları.** Kabuk "heredoc" içindeki `\n` / `\0` kaçışları gerçek baytlara dönüştü; üç ayrı aşamada tekrarlandı [015][018][021]. Quartus'un kabul etmediği ama simülatörün kabul ettiği döngü [021]; eski raporun okunması [021] | Derleme hataları | Bilinen tuzak not edildiği halde yeniden düşüldü: not almak yetmiyor, yöntemi değiştirmek gerekiyor |
| 7 | **Bakmadan yazma.** Var olmayan adlar (`DEV_COUNT`) [020]; ayrılmış sözcük `cell` [008]; `vga_r` / `vga_r[0]` pin adı uyuşmazlığı (yanlış bacak sürme riski, kod yazılırken fark edildi) [006] | Derleme / YZ'nin kendi denetimi | Pin adı sorunu için kalıcı çözüm yazıldı: her derlemede çalışan `check_pins.py` |
| 8 | **Yanlış test beklentileri.** Yeni testlerin ilk çalıştırmasındaki FAIL'lerin çoğu kodda değil testteydi [019][020][021] | Test çıktısı | YZ FAIL görünce önce hangisinin yanlış olduğunu ayırmalı; beklentiyi koda uydurmak cazip ama tehlikeli |
| 9 | **İstenmeyeni yapma.** İlk taslakta istenmeden kod yazıldı [000]; OS tasarımı atlanıp prompt'lara geçildi [001] | Kullanıcı fark etti | "Neyi" tartışmadan "nasıl"a geçme eğilimi |

**Açıklanamayan bir olay:** Aşama 10'da kullanıcının ilk denemesinde bir dosya reset
sonrası kayboldu. Yeniden üretilemedi, nedeni bulunamadı; günlükte açık duruyor [017].

## 5. İnsan katkısının belirleyici olduğu noktalar

- **Gereksinimler ve kapsam:** dosya sistemi, editör, 3B küp ve "çekirdek assembly ile
  yazılsın" kararı kullanıcıdan geldi [001][002].
- **Fiziksel dünya:** kart baskısını okumak, kablolamak, monitöre bakmak, video çekmek.
  Projedeki en büyük hata (yanlış şema) ancak kullanıcının gözlemiyle çözüldü.
- **Varsayımları düzeltmek:** besleme, tek kablo, klavyenin olmaması.
- **Onay:** protokol değişikliği gibi iki tarafı etkileyen kararlar [012].

Kullanıcı işletim sistemi ve dosya sistemi konularında yeniydi; her yeni kavram (SVC,
inode, snapshot, çift tampon) kodlamadan önce kısaca açıklandı ve belgelerde duruyor.

## 6. Prompt dersleri

1. **Bağlamı prompt'a değil dosyaya koy.** Somut bir anayasa dosyası prompt'ları dört
   kelimeye indirdi. Dosyada yazmayan her şey ise YZ'nin kararı oldu (mod 2'nin tam
   davranışı, editörde Tab, hatalı betik satırı) [018][019][021].
2. **"Planla uygula" hızlıdır ama kararı YZ'ye bırakır.** Aşama 8'den sonra kullanıcı
   planı ayrıca onaylamadı; YZ kararları sonda listeledi. Çekirdeğe ya da protokole
   dokunan aşamalarda önce planı görmek daha güvenliydi [015][020].
3. **Donanım durumunu prompt'a yaz.** "USB-Blaster takılı, termkey kapalı" gibi bir
   cümle en az beş kez bir turu kurtarırdı [014][016][020][021].
4. **Kısıtı söyle, yöntemi dayatma** [013].
5. **Gördüğünü yaz, yorumlama.** "Çalışmıyor" yerine "FAIL satır 887 yazdı" [021].
6. **Onay sorularına açık cevap ver.** Cevapsız kalan soru YZ'yi yoruma zorladı [006].
7. **Sınamayı açıkça iste.** "Kasıtlı hata koy, testin düştüğünü göster" ve "neyi
   kendin ölçebiliyorsan ölç" [009][011].

## 7. Değerlendirme

**YZ'nin güçlü olduğu yerler:** büyük ve tutarlı bir tasarımı aşamalara bölmek; üç dilde
(Verilog, assembly, C) kod ve onu sınayan düzenekleri yazmak; hatanın kök nedenini
bellekten okunan verilerle bulmak; kararları ve hataları belgelemek.

**Zayıf olduğu yerler:** fiziksel dünyayla ilgili her şey (hangi kart, hangi kablo,
ekranda ne var); kendi varsayımını sınamadan ilerleme; beklentisine uyan sonucu
sorgulamama; aynı araç tuzağına tekrar düşme.

**Genel sonuç:** Proje, tek bir kişinin bu sürede elle yazamayacağı büyüklükte ve
çalışır durumda. Bunu mümkün kılan YZ'nin kod yazması kadar, her adımın **bağımsız bir
yolla doğrulanması** ve YZ'nin göremediği yerde **insanın gözlemi** oldu. YZ'nin "çalışıyor"
demesi hiçbir aşamada yeterli sayılmadı; sayılmış olsaydı yukarıdaki tablonun ilk dört
satırı fark edilmeden kalırdı.
