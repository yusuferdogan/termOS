# TermOS — STM32F407 derleme dosyasi
#
#   make          derle (build/termos.elf, .bin, .map, .lst)
#   make flash    kart ustu ST-LINK ile yukle (OpenOCD) ve calistir
#   make size     bolum boyutlari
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

.PHONY: all flash size clean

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

clean:
	rm -rf $(BUILD)

-include $(DEPS)
