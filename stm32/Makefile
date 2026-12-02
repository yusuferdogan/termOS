# TermOS — STM32F407 derleme dosyasi
#
#   make          derle (build/termos.elf, .bin, .map, .lst)
#   make flash    kart ustu ST-LINK ile yukle (OpenOCD) ve calistir
#   make size     bolum boyutlari
#   make test     donanimdan bagimsiz C modullerini PC'de derleyip sinar (tests/)
#   make clean    build/ klasorunu sil
#
# MSYS2 UCRT64 kabugunda calistirilir (bkz. docs/TOOLCHAIN.md).

PREFIX  := arm-none-eabi-
CC      := $(PREFIX)gcc
OBJCOPY := $(PREFIX)objcopy
OBJDUMP := $(PREFIX)objdump
SIZE    := $(PREFIX)size
NM      := $(PREFIX)nm
OPENOCD := openocd

BUILD   := build
TARGET  := $(BUILD)/termos

# MSYS2 make, Windows'un TEMP/TMP degiskenlerini alt sureclere gecirmiyor
export TMP  := $(CURDIR)/$(BUILD)
export TEMP := $(CURDIR)/$(BUILD)

SRC_DIRS := src/kernel src/drivers src/tty src/vfs src/fs src/lib src/apps
ASM_SRCS := $(foreach d,$(SRC_DIRS),$(wildcard $(d)/*.S))
C_SRCS   := $(foreach d,$(SRC_DIRS),$(wildcard $(d)/*.c))
OBJS     := $(patsubst %.S,$(BUILD)/%.o,$(ASM_SRCS)) $(patsubst %.c,$(BUILD)/%.o,$(C_SRCS))
DEPS     := $(OBJS:.o=.d)

CPU      := -mcpu=cortex-m4 -mthumb -mfpu=fpv4-sp-d16 -mfloat-abi=hard
INCLUDES := -Iinclude
CFLAGS   := $(CPU) -std=c11 -Os -g3 -ffreestanding -ffunction-sections -fdata-sections \
            -Wall -Wextra -Werror $(INCLUDES) -MMD -MP
ASFLAGS  := $(CPU) -g3 -Wall -Werror -x assembler-with-cpp $(INCLUDES) -MMD -MP
LDFLAGS  := $(CPU) -nostdlib -nostartfiles -T termos.ld \
            -Wl,--gc-sections -Wl,-Map=$(TARGET).map -Wl,--fatal-warnings -Wl,--no-warn-rwx-segments
LDLIBS   := -lgcc

.PHONY: all flash size clean test

all: $(TARGET).elf $(TARGET).bin $(TARGET).lst size

$(BUILD)/%.o: %.S
	@mkdir -p $(dir $@)
	$(CC) $(ASFLAGS) -c $< -o $@

$(BUILD)/%.o: %.c
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) -c $< -o $@

$(TARGET).elf: $(OBJS) termos.ld
	$(CC) $(LDFLAGS) $(OBJS) $(LDLIBS) -o $@

$(TARGET).bin: $(TARGET).elf
	$(OBJCOPY) -O binary $< $@

$(TARGET).lst: $(TARGET).elf
	$(OBJDUMP) -d -S $< > $@

size: $(TARGET).elf
	$(SIZE) $<

# Kart ustu ST-LINK (SWD). "verify": yazilani geri okuyup karsilastirir.
flash: $(TARGET).elf
	$(OPENOCD) -f board/stm32f4discovery.cfg \
	    -c "program $(TARGET).elf verify reset exit"

# PC'de birim testleri: kartin derleyicisi degil, bu bilgisayarin gcc'si kullanilir.
HOST_CC     := gcc
HOST_CFLAGS := -std=c11 -O1 -g -Wall -Wextra -Werror -Iinclude
TTY_PORTABLE := src/tty/ansi.c src/tty/console.c src/tty/ldisc.c

$(BUILD)/test_tty.exe: tests/test_tty.c $(TTY_PORTABLE) $(wildcard include/*.h)
	@mkdir -p $(BUILD)
	$(HOST_CC) $(HOST_CFLAGS) tests/test_tty.c $(TTY_PORTABLE) -o $@

$(BUILD)/test_vfs.exe: tests/test_vfs.c src/vfs/vfs.c $(wildcard include/*.h)
	@mkdir -p $(BUILD)
	$(HOST_CC) $(HOST_CFLAGS) tests/test_vfs.c src/vfs/vfs.c -o $@

$(BUILD)/test_termfs.exe: tests/test_termfs.c src/fs/termfs.c src/vfs/vfs.c $(wildcard include/*.h)
	@mkdir -p $(BUILD)
	$(HOST_CC) $(HOST_CFLAGS) tests/test_termfs.c src/fs/termfs.c src/vfs/vfs.c -o $@

$(BUILD)/test_snapshot.exe: tests/test_snapshot.c src/fs/snapshot.c src/fs/termfs.c src/vfs/vfs.c $(wildcard include/*.h)
	@mkdir -p $(BUILD)
	$(HOST_CC) $(HOST_CFLAGS) tests/test_snapshot.c src/fs/snapshot.c src/fs/termfs.c src/vfs/vfs.c -o $@

SHELL_PORTABLE := src/apps/shell.c src/apps/lineedit.c src/apps/edit.c src/apps/top.c src/lib/errtext.c src/lib/fmt.c src/apps/cube.c src/apps/snake.c src/vfs/vfs.c src/vfs/devfs.c src/vfs/gfxdev.c src/fs/termfs.c $(TTY_PORTABLE)

$(BUILD)/test_shell.exe: tests/test_shell.c tests/host_env.h $(SHELL_PORTABLE) $(wildcard include/*.h)
	@mkdir -p $(BUILD)
	$(HOST_CC) $(HOST_CFLAGS) tests/test_shell.c $(SHELL_PORTABLE) -o $@

$(BUILD)/test_edit.exe: tests/test_edit.c tests/host_env.h $(SHELL_PORTABLE) $(wildcard include/*.h)
	@mkdir -p $(BUILD)
	$(HOST_CC) $(HOST_CFLAGS) tests/test_edit.c $(SHELL_PORTABLE) -o $@

$(BUILD)/test_top.exe: tests/test_top.c tests/host_env.h $(SHELL_PORTABLE) $(wildcard include/*.h)
	@mkdir -p $(BUILD)
	$(HOST_CC) $(HOST_CFLAGS) tests/test_top.c $(SHELL_PORTABLE) -o $@

$(BUILD)/test_snake.exe: tests/test_snake.c tests/host_env.h $(SHELL_PORTABLE) $(wildcard include/*.h)
	@mkdir -p $(BUILD)
	$(HOST_CC) $(HOST_CFLAGS) tests/test_snake.c $(SHELL_PORTABLE) -o $@

$(BUILD)/test_cube.exe: tests/test_cube.c tests/host_env.h $(SHELL_PORTABLE) $(wildcard include/*.h)
	@mkdir -p $(BUILD)
	$(HOST_CC) $(HOST_CFLAGS) tests/test_cube.c $(SHELL_PORTABLE) -lm -o $@

test: $(BUILD)/test_tty.exe $(BUILD)/test_vfs.exe $(BUILD)/test_termfs.exe $(BUILD)/test_snapshot.exe $(BUILD)/test_shell.exe $(BUILD)/test_edit.exe $(BUILD)/test_top.exe $(BUILD)/test_cube.exe $(BUILD)/test_snake.exe
	$(BUILD)/test_tty.exe
	$(BUILD)/test_vfs.exe
	$(BUILD)/test_termfs.exe
	$(BUILD)/test_snapshot.exe
	$(BUILD)/test_shell.exe
	$(BUILD)/test_edit.exe
	$(BUILD)/test_top.exe
	$(BUILD)/test_cube.exe
	$(BUILD)/test_snake.exe

clean:
	rm -rf $(BUILD)

-include $(DEPS)
