# fpga/Makefile — simulasyon, Quartus derlemesi ve karta yukleme
#
#   make sim       tum testbench'leri calistir (Icarus Verilog)
#   make build     Quartus projesini kur, derle, pinleri dogrula
#   make program   derlenen tasarimi JTAG ile FPGA'ya yukle (gecici; flash'a yazmaz)
#   make clean     uretilen dosyalari sil
#
# Gereken araclar PATH'te olmali: iverilog, vvp, quartus_sh, quartus_pgm, python

IVERILOG   ?= iverilog
VVP        ?= vvp
QUARTUS_SH ?= quartus_sh
QUARTUS_PGM ?= quartus_pgm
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

# Her testbench ve ihtiyac duydugu RTL dosyalari
TB_vga_timing_tb := rtl/vga_timing.v
TB_top_tb        := rtl/top.v rtl/vga_timing.v
TESTBENCHES      := vga_timing_tb top_tb

.PHONY: sim build program clean $(TESTBENCHES)

sim: $(TESTBENCHES)
	@echo "sim: tum testbench'ler PASS"

# Bir testbench'i derle, calistir; ciktida PASS yoksa ya da FAIL varsa hata ver
$(TESTBENCHES):
	@mkdir -p $(SIM_BUILD)
	$(IVERILOG) -g2001 -Wall -o $(SIM_BUILD)/$@.vvp sim/$@.v $(TB_$@)
	$(VVP) $(SIM_BUILD)/$@.vvp > $(SIM_BUILD)/$@.log
	@cat $(SIM_BUILD)/$@.log
	@grep -q "^PASS" $(SIM_BUILD)/$@.log
	@! grep -q "FAIL" $(SIM_BUILD)/$@.log

build: $(SOF)

$(SOF): $(RTL) quartus/project.tcl quartus/pins.tcl quartus/$(PROJECT).sdc
	cd quartus && $(QUARTUS_SH) -t project.tcl
	cd quartus && $(QUARTUS_SH) --flow compile $(PROJECT)
	$(PYTHON) ../tools/check_pins.py quartus/pins.tcl $(PIN_REPORT)

# Gecici yukleme (SRAM): guc kesilince kaybolur, konfigurasyon flash'ina dokunmaz.
program: $(SOF)
	$(PYTHON) ../tools/check_pins.py quartus/pins.tcl $(PIN_REPORT)
	cd quartus && $(QUARTUS_PGM) -m jtag -c USB-Blaster -o "p;output_files/$(PROJECT).sof"

clean:
	rm -rf $(SIM_BUILD) quartus/db quartus/incremental_db quartus/output_files
	rm -f quartus/$(PROJECT).qpf quartus/$(PROJECT).qsf quartus/*.qws
