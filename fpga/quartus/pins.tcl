# pins.tcl — TermOS GPU pin atamalari (A-C4E6, Cyclone IV E EP4CE10E22C8N)
#
# Kullanim: fpga klasorunden "make build" (project.tcl bu dosyayi source eder).
#
# KURAL (CLAUDE.md bolum 4): Pin numaralari ASLA tahmin edilmez.
# Kaynak: KARTIN USTUNDEKI BASKI (pin tablosu), kullanicinin cektigi fotograftan
# okundu: docs/img/board_top.jpg. Ayrinti ve dogrulama durumu:
# docs/PIN_CHECKLIST.md
#
# Not: Daha once kullanilan sema PDF'i baska bir karta aitti; oradan okunan
# pinler (saat disinda) yanlisti ve tamamen birakildi.
#
# Hala PIN_TODO olan bir sinyal varsa script hata verip durur. Istisna:
# not_used_yet listesindeki sinyaller tasarimda henuz yoktur, onlar icin
# yalnizca uyari verilir.

# Tasarimda henuz kullanilmayan sinyaller. Ilgili asamaya gelince pin secilir
# ve sinyal bu listeden cikarilir. (Su an bos: butun sinyaller atanmis durumda.)
set not_used_yet {}

set todo_count 0

# Bir sinyale pin ve 3.3-V LVTTL standardi atar. Pin hala PIN_TODO ise atama
# yapmaz; sinyal not_used_yet listesinde degilse sayaci artirir.
proc assign_pin {signal pin} {
    global todo_count not_used_yet
    if {$pin eq "PIN_TODO"} {
        if {[lsearch -exact $not_used_yet $signal] >= 0} {
            post_message -type warning "pins.tcl: '$signal' henuz atanmadi (ileriki asama)"
        } else {
            post_message -type warning "pins.tcl: '$signal' icin pin atanmamis (PIN_TODO)"
            incr todo_count
        }
        return
    }
    set_location_assignment $pin -to $signal
    set_instance_assignment -name IO_STANDARD "3.3-V LVTTL" -to $signal
}

# ---------------------------------------------------------------------------
# Genel ayarlar
# ---------------------------------------------------------------------------
# Kullanilmayan butun pinler giris + tri-state: kart uzerindeki diger
# bilesenleri (7 segment, LED'ler, LCD soketi vb.) yanlislikla surmeyelim.
set_global_assignment -name RESERVE_ALL_UNUSED_PINS_WEAK_PULLUP "AS INPUT TRI-STATED"
# Varsayilan G/C standardi
set_global_assignment -name STRATIX_DEVICE_IO_STANDARD "3.3-V LVTTL"
# PIN_101 cift amacli (nCEO) ve bu kartta LCD soketinin D0 hattina gidiyor.
# Varsayilan ayarda Quartus bu bacagi yapilandirmadan sonra 0'a surer; normal
# G/C yaparak diger kullanilmayan pinler gibi tri-state kalmasini sagliyoruz.
set_global_assignment -name CYCLONEII_RESERVE_NCEO_AFTER_CONFIGURATION "USE AS REGULAR IO"

# ---------------------------------------------------------------------------
# Saat ve reset
# ---------------------------------------------------------------------------
assign_pin clk_50m   PIN_23    ;# baski: CLK_50M P23. Donanimda dogrulandi.
# Kartta ayri bir reset butonu yok. Reset olarak K4 "DEV-CLR" kullaniliyor:
# basili = 0 (donanimda dogrulandi). Bacak cift amacli (DEV_CLRn); Quartus'ta
# "device-wide reset" secenegi kapali oldugu surece normal G/C'dir.
assign_pin rst_n     PIN_87    ;# baski: K4 DEV-CLR P87
# Test butonu: K5 "DEV-OE", basili = 0 (donanimda dogrulandi). Basiliyken metin
# yerine renk cubuklari gosterilir. Bacak cift amacli (DEV_OE); "device-wide
# output enable" secenegi kapali oldugu surece normal G/C'dir.
assign_pin btn_test_n PIN_86   ;# baski: K5 DEV-OE P86

# ---------------------------------------------------------------------------
# VGA — baskida kanal basina tek pin var (COLOR_BITS = 1, 8 renk)
# top.v'de renk portlari [COLOR_BITS-1:0] vektoru oldugu icin Quartus'taki
# pin adlari vga_r[0] bicimindedir (koseli parantez Tcl'de {} ile korunur).
# ---------------------------------------------------------------------------
assign_pin vga_hs     PIN_142  ;# baski: VGA HS P142
assign_pin vga_vs     PIN_143  ;# baski: VGA VS P143
assign_pin {vga_r[0]} PIN_2    ;# baski: VGA R P2
assign_pin {vga_g[0]} PIN_1    ;# baski: VGA G P1
assign_pin {vga_b[0]} PIN_144  ;# baski: VGA B P144

# ---------------------------------------------------------------------------
# PS/2 klavye
# ---------------------------------------------------------------------------
assign_pin ps2_clk   PIN_11    ;# baski: PS/2 SCK P11
assign_pin ps2_data  PIN_10    ;# baski: PS/2 DATA P10

# ---------------------------------------------------------------------------
# Seri port (opsiyonel) — MAX232 uzerinden DB9, yani RS232 seviyesi.
# STM32'ye dogrudan baglanmaz. Baskida "TX P113, RX P114" yaziyor; RX'in FPGA
# girisi oldugu VARSAYILDI, uart_rx kullanilmadan once dogrulanacak.
# ---------------------------------------------------------------------------
assign_pin uart_rx   PIN_114   ;# baski: MAX232 RX P114 (yon dogrulanmadi)

# ---------------------------------------------------------------------------
# STM32 baglantisi (SPI2 + KEY_IRQ) — J4 basliginin UST sirasi, ortadaki GND'nin
# iki yani. Kullanici onayiyla secildi (2026-11-25). Baskidaki sira:
#   ... P43  P46  P50  GND  P51  P53 ...
# Kablolar Asama 4'te takilacak; donanimda henuz denenmedi.
# ---------------------------------------------------------------------------
assign_pin spi_nss   PIN_43    ;# J4 "P43"  <- STM32 PB12
assign_pin spi_mosi  PIN_46    ;# J4 "P46"  <- STM32 PB15
assign_pin spi_sck   PIN_50    ;# J4 "P50"  <- STM32 PB13
assign_pin spi_miso  PIN_51    ;# J4 "P51"  -> STM32 PB14
assign_pin key_irq   PIN_53    ;# J4 "P53"  -> STM32 PB11
# SPI girislerinde FPGA ici zayif pull-up: STM32 bagli degilken (ya da reset'te,
# pinleri henuz kurulmamisken) hatlar bosta kalip rastgele komut uretmesin.
# NSS = 1 pasif demektir; SCK ve MOSI'nin seviyesi NSS pasifken onemsizdir.
set_instance_assignment -name WEAK_PULL_UP_RESISTOR ON -to spi_nss
set_instance_assignment -name WEAK_PULL_UP_RESISTOR ON -to spi_sck
set_instance_assignment -name WEAK_PULL_UP_RESISTOR ON -to spi_mosi
# PS/2 hatlari acik kollektorludur ve bosta 1'dir; klavye takili degilken de 1 okunsun
set_instance_assignment -name WEAK_PULL_UP_RESISTOR ON -to ps2_clk
set_instance_assignment -name WEAK_PULL_UP_RESISTOR ON -to ps2_data

# ---------------------------------------------------------------------------
# Buzzer — pin baskidan; hangi seviyede sustugu top.v'deki BUZZER_OFF
# parametresinde (donanim testiyle belirlenir, bkz. PIN_CHECKLIST.md).
# ---------------------------------------------------------------------------
assign_pin buzzer    PIN_141   ;# baski: BELL P141

# ---------------------------------------------------------------------------
# Kalp atisi LED'i — D8: 0 = yanar. Donanimda dogrulandi.
# ---------------------------------------------------------------------------
assign_pin led       PIN_84    ;# baski: D8 P84

# ---------------------------------------------------------------------------
if {$todo_count > 0} {
    post_message -type error "pins.tcl: $todo_count sinyalin pini eksik. docs/PIN_CHECKLIST.md'ye bak."
    error "pins.tcl: $todo_count adet PIN_TODO var"
}
post_message "pins.tcl: gerekli tum pinler atandi."
