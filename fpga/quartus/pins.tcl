# pins.tcl — TermOS GPU pin atamalari (A-C4E6, Cyclone IV E EP4CE10E22C8N)
#
# Kullanim (Quartus projesi acikken):
#   quartus_sh -t pins.tcl            (proje klasorunden; proje Asama 1'de kurulacak)
#   ya da Quartus: Tools > Tcl Scripts
#
# KURAL (CLAUDE.md bolum 4): Pin numaralari ASLA tahmin edilmez.
# Kaynak: kartin semasi (OurFPGA.com, "fpga-kit-cyclone-iv-ep4ce6-schema-pdf.pdf",
# 2016/12/9 tarihli tek sayfa). Sema EP4CE6E22C8 icin cizilmis; karttaki cip
# EP4CE10E22C8N. Ikisi ayni 144 bacakli pakettir. Okunan pinlerin islevleri
# Altera'nin EP4CE10 pin listesiyle (ep4ce10.xls) capraz kontrol edildi.
# Ayrinti ve dogrulama durumu: docs/PIN_CHECKLIST.md
#
# DURUM: Pinler semadan okundu, DONANIMDA HENUZ DOGRULANMADI.
#
# Hala PIN_TODO olan bir sinyal varsa script hata verip durur; boylece eksik
# pinli bir tasarim yanlislikla karta yuklenmez. Istisna: asagidaki
# not_used_yet listesindeki sinyaller tasarimda henuz yoktur, onlar icin
# yalnizca uyari verilir.

# Tasarimda henuz kullanilmayan sinyaller. Ilgili asamaya gelince pin secilir
# ve sinyal bu listeden cikarilir.
#   spi_*, key_irq : Asama 3'te secilecek (bkz. PIN_CHECKLIST.md bolum 4)
set not_used_yet {spi_sck spi_mosi spi_miso spi_nss key_irq}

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
# bilesenleri (LED, SDRAM, 7 segment vb.) yanlislikla surmeyelim.
set_global_assignment -name RESERVE_ALL_UNUSED_PINS_WEAK_PULLUP "AS INPUT TRI-STATED"
# Varsayilan G/C standardi
set_global_assignment -name STRATIX_DEVICE_IO_STANDARD "3.3-V LVTTL"
# vga_hs, PIN_101'e bagli; bu bacak cift amacli (nCEO). Normal G/C olarak
# kullanabilmek icin bu ayar sart, yoksa Fitter hata verir.
set_global_assignment -name CYCLONEII_RESERVE_NCEO_AFTER_CONFIGURATION "USE AS REGULAR IO"

# ---------------------------------------------------------------------------
# Saat ve reset
# ---------------------------------------------------------------------------
assign_pin clk_50m   PIN_23    ;# FPGA_CLK: 50 MHz osilator, R3 (33R) uzerinden. CLK1 girisi.
assign_pin rst_n     PIN_25    ;# RESET butonu: basili = 0 (R2 10K pull-up, C10). CLK3 girisi.

# ---------------------------------------------------------------------------
# VGA — kanal basina 1 bit (COLOR_BITS = 1, 8 renk)
# R/G/B hatlarinda 1K, senkron hatlarinda 33R seri direnc var.
# top.v'de renk portlari [COLOR_BITS-1:0] vektoru oldugu icin Quartus'taki
# pin adlari vga_r[0] bicimindedir (koseli parantez Tcl'de {} ile korunur).
# ---------------------------------------------------------------------------
assign_pin vga_hs    PIN_101   ;# VGA_HSYNC (cift amacli: nCEO, yukaridaki ayara bak)
assign_pin vga_vs    PIN_103   ;# VGA_VSYNC (cift amacli: CLKUSR; varsayilan ayarda normal G/C)
assign_pin {vga_r[0]} PIN_106  ;# VGA_R
assign_pin {vga_g[0]} PIN_105  ;# VGA_G
assign_pin {vga_b[0]} PIN_104  ;# VGA_B

# ---------------------------------------------------------------------------
# PS/2 klavye — hatlarda 470R seri direnc ve 5 V'a 10K pull-up var
# (PIN_CHECKLIST.md'deki 5 V notuna bak; Asama 6'dan once degerlendirilecek).
# ---------------------------------------------------------------------------
assign_pin ps2_clk   PIN_119   ;# PS_CLOCK
assign_pin ps2_data  PIN_120   ;# PS_DATA

# ---------------------------------------------------------------------------
# Seri port (opsiyonel) — MAX3232 uzerinden DB9, yani RS232 seviyesi.
# FPGA tarafi 3.3 V. STM32'ye dogrudan baglanmaz.
# ---------------------------------------------------------------------------
assign_pin uart_rx   PIN_115   ;# UART_RXD (MAX3232 R1OUT)

# ---------------------------------------------------------------------------
# STM32 baglantisi (SPI2 + KEY_IRQ) — HENUZ SECILMEDI.
# Kartin butun genisleme pinleri baska bir bilesenle paylasimli; aday pinler
# ve gerekcesi PIN_CHECKLIST.md bolum 4'te. Secim kullanici onayiyla yapilacak.
# ---------------------------------------------------------------------------
assign_pin spi_sck   PIN_TODO  ;# STM32 PB13
assign_pin spi_mosi  PIN_TODO  ;# STM32 PB15
assign_pin spi_miso  PIN_TODO  ;# STM32 PB14
assign_pin spi_nss   PIN_TODO  ;# STM32 PB12
assign_pin key_irq   PIN_TODO  ;# STM32 PB11

# ---------------------------------------------------------------------------
# Buzzer — BEEP, PNP transistor (8550) uzerinden: 0 = ses, 1 = sessiz.
# Hatta 3.3 V'a 10K pull-up var. Tasarim bu pini surekli 1'de tutar.
# ---------------------------------------------------------------------------
assign_pin buzzer    PIN_110   ;# BEEP

# ---------------------------------------------------------------------------
# Kalp atisi LED'i — kart ustu LED1: 0 = yanar (anot 3.3 V'ta, 470R seri).
# ---------------------------------------------------------------------------
assign_pin led       PIN_84    ;# LED1

# ---------------------------------------------------------------------------
if {$todo_count > 0} {
    post_message -type error "pins.tcl: $todo_count sinyalin pini eksik. docs/PIN_CHECKLIST.md'ye bak."
    error "pins.tcl: $todo_count adet PIN_TODO var"
}
post_message "pins.tcl: gerekli tum pinler atandi."
