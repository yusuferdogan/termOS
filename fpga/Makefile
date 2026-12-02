# fpga/Makefile — simulasyon, Quartus derlemesi ve karta yukleme
#
#   make gen       font ve acilis ekrani hex dosyalarini yeniden uret
#   make sim       tum testbench'leri calistir (Icarus Verilog)
#   make frame     simulasyondaki kareleri PNG'ye cevir (docs/img/stage2_boot.png, stage3_spi.png)
#   make build     Quartus projesini kur, derle, pinleri dogrula
#   make program   derlenen tasarimi JTAG ile FPGA'ya yukle (gecici; flash'a yazmaz)
#   make flash     tasarimi konfigurasyon flash'ina yaz (kalici; guc kesilse de kalir)
#   make clean     uretilen dosyalari sil
#
# Gereken araclar PATH'te olmali: iverilog, vvp, quartus_sh, quartus_pgm, python

IVERILOG   ?= iverilog
VVP        ?= vvp
QUARTUS_SH ?= quartus_sh
QUARTUS_PGM ?= quartus_pgm
QUARTUS_CPF ?= quartus_cpf
PYTHON     ?= python

PROJECT    := termos_gpu
RTL        := $(wildcard rtl/*.v)
SIM_BUILD  := sim/build
SOF        := quartus/output_files/$(PROJECT).sof
PIN_REPORT := quartus/output_files/$(PROJECT).pin

# MSYS2 make, Windows'un TEMP/TMP degiskenlerini alt sureclere gecirmiyor;
# iverilog o zaman var olmayan C:\TEMP'e yazmaya calisip hata veriyor.
# Gecici dosyalar icin kendi klasorumuzu gosteriyoruz.
export TMP  := $(CURDIR)/$(SIM_BUILD)
export TEMP := $(TMP)

# Uretilen bellek icerikleri ($readmemh). Quartus bunlari proje klasorunden
# (quartus/), testbench'ler fpga/ klasorunden "quartus/..." yoluyla okur.
FONT_HEX   := quartus/font8x16.hex
BOOT_HEX   := quartus/bootscreen.hex
FONT_BDF   := ../tools/fonts/spleen-8x16.bdf
HEX_FILES  := $(FONT_HEX) $(BOOT_HEX)

# Her testbench ve ihtiyac duydugu dosyalar
TB_vga_timing_tb    := rtl/vga_timing.v
TB_font_rom_tb      := rtl/font_rom.v
TB_text_ram_tb      := rtl/text_ram.v
TB_text_renderer_tb := sim/vga_checker.v rtl/text_renderer.v rtl/text_ram.v rtl/font_rom.v rtl/vga_timing.v
TB_spi_slave_tb     := rtl/spi_slave.v
TB_cmd_decoder_tb   := rtl/cmd_decoder.v rtl/spi_slave.v rtl/text_ram.v rtl/gfx_fifo.v
TB_ps2_rx_tb        := rtl/ps2_rx.v
TB_key_fifo_tb      := rtl/key_fifo.v
TB_top_tb           := sim/vga_checker.v $(RTL)
TB_gfx_raster_tb    := rtl/gfx_raster.v rtl/gfx_fifo.v
TB_gfx_top_tb       := $(RTL)
TESTBENCHES         := vga_timing_tb font_rom_tb text_ram_tb text_renderer_tb spi_slave_tb cmd_decoder_tb ps2_rx_tb key_fifo_tb top_tb gfx_raster_tb gfx_top_tb

.PHONY: gen sim frame build program flash clean $(TESTBENCHES)

gen: $(HEX_FILES)

$(FONT_HEX): ../tools/font2hex.py $(FONT_BDF)
	$(PYTHON) ../tools/font2hex.py $(FONT_BDF) $@

$(BOOT_HEX): ../tools/make_bootscreen.py
	$(PYTHON) ../tools/make_bootscreen.py $@

sim: $(TESTBENCHES)
	@echo "sim: tum testbench'ler PASS"

# top_tb iki kareyi PPM olarak doker: acilis ekrani ve SPI komutlarindan sonraki ekran
frame: top_tb
	$(PYTHON) ../tools/ppm2png.py $(SIM_BUILD)/boot_frame.ppm ../docs/img/stage2_boot.png
	$(PYTHON) ../tools/ppm2png.py $(SIM_BUILD)/spi_frame.ppm ../docs/img/stage3_spi.png

# Bir testbench'i derle, calistir; ciktida PASS yoksa ya da FAIL varsa hata ver
$(TESTBENCHES): $(HEX_FILES)
	@mkdir -p $(SIM_BUILD)
	$(IVERILOG) -g2001 -Wall -o $(SIM_BUILD)/$@.vvp sim/$@.v $(TB_$@)
	$(VVP) $(SIM_BUILD)/$@.vvp > $(SIM_BUILD)/$@.log
	@cat $(SIM_BUILD)/$@.log
	@grep -q "^PASS" $(SIM_BUILD)/$@.log
	@! grep -q "FAIL" $(SIM_BUILD)/$@.log

build: $(SOF)

$(SOF): $(RTL) $(HEX_FILES) quartus/project.tcl quartus/pins.tcl quartus/$(PROJECT).sdc
	cd quartus && $(QUARTUS_SH) -t project.tcl
	cd quartus && $(QUARTUS_SH) --flow compile $(PROJECT)
	$(PYTHON) ../tools/check_pins.py quartus/pins.tcl $(PIN_REPORT)

# Gecici yukleme (SRAM): guc kesilince kaybolur, konfigurasyon flash'ina dokunmaz.
program: $(SOF)
	$(PYTHON) ../tools/check_pins.py quartus/pins.tcl $(PIN_REPORT)
	cd quartus && $(QUARTUS_PGM) -m jtag -c USB-Blaster -o "p;output_files/$(PROJECT).sof"

# Kalici yukleme: tasarimi kartin konfigurasyon flash'ina (U7, baskida "EPCS16 / M25P16")
# yazar; kart her enerjilendiginde bu tasarimla acilir. Flash'taki onceki icerik silinir.
# Yazma JTAG uzerinden dolayli yapilir (.jic): Quartus once FPGA'ya gecici bir flash
# yukleyici koyar; bu yuzden sonunda tasarim .sof ile yeniden yuklenir.
JIC := quartus/output_files/$(PROJECT).jic
FLASH_DEVICE ?= EPCS16
FPGA_DEVICE ?= EP4CE10

flash: $(SOF)
	$(PYTHON) ../tools/check_pins.py quartus/pins.tcl $(PIN_REPORT)
	cd quartus && $(QUARTUS_CPF) -c -d $(FLASH_DEVICE) -s $(FPGA_DEVICE) output_files/$(PROJECT).sof output_files/$(PROJECT).jic
	cd quartus && $(QUARTUS_PGM) -m jtag -c USB-Blaster -o "pvi;output_files/$(PROJECT).jic"
	cd quartus && $(QUARTUS_PGM) -m jtag -c USB-Blaster -o "p;output_files/$(PROJECT).sof"

clean:
	rm -rf $(SIM_BUILD) quartus/db quartus/incremental_db quartus/output_files
	rm -f quartus/$(PROJECT).qpf quartus/$(PROJECT).qsf quartus/*.qws
