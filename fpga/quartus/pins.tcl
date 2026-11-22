# pins.tcl — TermOS GPU pin atamalari (A-C4E6, Cyclone IV E)
#
# Kullanim (Quartus projesi acikken):
#   quartus_sh -t pins.tcl            (proje klasorunden; proje Asama 1'de kurulacak)
#   ya da Quartus: Tools > Tcl Scripts
#
# KURAL (CLAUDE.md bolum 4): Pin numaralari ASLA tahmin edilmez. Asagidaki her
# PIN_TODO, kartin semasindan/satici pin tablosundan okunup "PIN_xx" biciminde
# elle doldurulacak. Kontrol listesi: docs/PIN_CHECKLIST.md
#
# Bu script, tek bir PIN_TODO bile kalmissa hata verip durur; boylece eksik
# pinli bir tasarim yanlislikla karta yuklenmez.

set todo_count 0

# Bir sinyale pin ve 3.3-V LVTTL standardi atar. Pin hala PIN_TODO ise atama
# yapmaz, sayaci artirir.
proc assign_pin {signal pin} {
    global todo_count
    if {$pin eq "PIN_TODO"} {
        post_message -type warning "pins.tcl: '$signal' icin pin atanmamis (PIN_TODO)"
        incr todo_count
        return
    }
    set_location_assignment $pin -to $signal
    set_instance_assignment -name IO_STANDARD "3.3-V LVTTL" -to $signal
}

# ---------------------------------------------------------------------------
# Genel ayarlar
# ---------------------------------------------------------------------------
# Kullanilmayan butun pinler giris + tri-state: kart uzerindeki diger
# bilesenleri (LED, buzzer, SDRAM vb.) yanlislikla surmeyelim.
set_global_assignment -name RESERVE_ALL_UNUSED_PINS_WEAK_PULLUP "AS INPUT TRI-STATED"
# Varsayilan G/C standardi
set_global_assignment -name STRATIX_DEVICE_IO_STANDARD "3.3-V LVTTL"

# ---------------------------------------------------------------------------
# Saat ve reset
# ---------------------------------------------------------------------------
assign_pin clk_50m   PIN_TODO   ;# 50 MHz osilator
assign_pin rst_n     PIN_TODO   ;# reset butonu (aktif seviyesi semadan dogrulanacak)

# ---------------------------------------------------------------------------
# VGA
# Kanal basina bit sayisi (COLOR_BITS) semadan dogrulanacak. 1 bit ise asagidaki
# gibi kalir; birden fazlaysa vga_r[0], vga_r[1], ... seklinde cogaltilir.
# ---------------------------------------------------------------------------
assign_pin vga_hs    PIN_TODO
assign_pin vga_vs    PIN_TODO
assign_pin vga_r     PIN_TODO
assign_pin vga_g     PIN_TODO
assign_pin vga_b     PIN_TODO

# ---------------------------------------------------------------------------
# PS/2 klavye
# ---------------------------------------------------------------------------
assign_pin ps2_clk   PIN_TODO
assign_pin ps2_data  PIN_TODO

# ---------------------------------------------------------------------------
# Seri port (opsiyonel, yalnizca FPGA icinde kullanilir)
# ---------------------------------------------------------------------------
assign_pin uart_rx   PIN_TODO

# ---------------------------------------------------------------------------
# STM32 baglantisi (SPI2 + KEY_IRQ). Bunlar kartin bos genisleme basligindaki
# pinlerden secilecek; secilen pinlerin kartta baska bir bilesene bagli
# olmadigi semadan kontrol edilecek.
# ---------------------------------------------------------------------------
assign_pin spi_sck   PIN_TODO   ;# STM32 PB13
assign_pin spi_mosi  PIN_TODO   ;# STM32 PB15
assign_pin spi_miso  PIN_TODO   ;# STM32 PB14
assign_pin spi_nss   PIN_TODO   ;# STM32 PB12
assign_pin key_irq   PIN_TODO   ;# STM32 PB11

# ---------------------------------------------------------------------------
# Buzzer: kart acilista otuyor. Tasarim bu pini pasif seviyede tutacak.
# Pin ve aktif seviye semadan dogrulanacak.
# ---------------------------------------------------------------------------
assign_pin buzzer    PIN_TODO

# ---------------------------------------------------------------------------
if {$todo_count > 0} {
    post_message -type error "pins.tcl: $todo_count sinyalin pini eksik. docs/PIN_CHECKLIST.md'ye bak."
    error "pins.tcl: $todo_count adet PIN_TODO var"
}
post_message "pins.tcl: tum pinler atandi."
