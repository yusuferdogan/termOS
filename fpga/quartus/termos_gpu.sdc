# termos_gpu.sdc — zamanlama kisitlari
# Tek saat: kart ustu 50 MHz osilator (periyot 20 ns)
create_clock -name clk_50m -period 20.000 [get_ports clk_50m]
derive_clock_uncertainty

# Reset butonu asenkron; top.v icinde 2 FF ile senkronize ediliyor.
set_false_path -from [get_ports rst_n]
# Test butonu asenkron; top.v icinde 2 FF ile senkronize ediliyor.
set_false_path -from [get_ports btn_test_n]
# SPI girisleri asenkron; spi_slave.v icinde 2 FF ile senkronize ediliyor.
# MISO ve KEY_IRQ, STM32 tarafinda SCK'ye gore orneklenir (50 MHz'e gore degil).
set_false_path -from [get_ports {spi_sck spi_mosi spi_nss}]
set_false_path -to   [get_ports {spi_miso key_irq}]

# Yavas / asenkron cikislar: zamanlama analizine girmez.
set_false_path -to [get_ports {buzzer led}]
# VGA cikislari tek kaydediciden cikar; monitor tarafinda saat olmadigi icin
# kurulum/tutma kisiti yok.
set_false_path -to [get_ports {vga_hs vga_vs vga_r[*] vga_g[*] vga_b[*]}]
set_false_path -from [get_ports {ps2_clk ps2_data}]
