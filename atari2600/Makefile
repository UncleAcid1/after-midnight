# Midnight Mansion 2600 (CDFJ+). Needs dasm, arm-none-eabi-gcc and python3.
#   make          build build/MidnightMansion.bin
#   make run      build and play in Stella
#   make clean

PY      ?= python3
DASM    ?= dasm
CC      = arm-none-eabi-gcc
OBJCOPY = arm-none-eabi-objcopy
SIZE    = arm-none-eabi-size
STELLA  ?= stella

B   = build
GEN = $(B)/gen
ROM = $(B)/MidnightMansion.bin

ARCH   = -mcpu=arm7tdmi -march=armv4t -mthumb
CFLAGS = $(ARCH) -std=gnu11 -O2 -Wall -Wno-unused-function -ffunction-sections -fdata-sections \
         -fno-builtin -ffreestanding -fno-tree-loop-distribute-patterns -Isrc -Isrc/arm -I$(GEN)
LDFLAGS = $(ARCH) -nostartfiles -nostdlib -Wl,--gc-sections -Wl,--build-id=none -Wl,-Map=$(B)/arm.map

ARM_SRC = $(wildcard src/arm/*.c)
ARM_OBJ = $(patsubst src/arm/%.c,$(B)/arm/%.o,$(ARM_SRC)) $(B)/arm/boot.o $(B)/arm/mansion_data.o $(B)/arm/art.o
DASMINC = -Ivendor/cdfjplus -I$(GEN) -I$(B)

.PHONY: all run clean
all: $(ROM)

$(GEN)/mansion_data.h: tools/build_data.py tools/mmdata.py tools/rangecoder.py
	$(PY) tools/build_data.py $(GEN)
$(GEN)/mansion_data.c: $(GEN)/mansion_data.h

$(GEN)/art.h: art/sprites.txt tools/art2c.py
	$(PY) tools/art2c.py $(GEN)
$(GEN)/art.c: $(GEN)/art.h

$(GEN)/layout.inc: src/layout.h tools/gen_layout.py
	@mkdir -p $(GEN)
	$(PY) tools/gen_layout.py $< $@

# pass 1: the kernel alone, for the routine addresses the ARM needs
$(GEN)/kernel_syms.h: src/6502/main.asm $(GEN)/layout.inc
	@mkdir -p $(B)
	printf '\0' > $(B)/armcode.bin
	$(DASM) $< -f3 $(DASMINC) -o$(B)/pass1.bin -s$(B)/pass1.sym > /dev/null
	$(PY) tools/gen_ksyms.py $(B)/pass1.sym $@

$(B)/arm/%.o: src/arm/%.c src/arm/game.h src/arm/cdfj.h src/layout.h $(GEN)/mansion_data.h $(GEN)/art.h $(GEN)/kernel_syms.h
	@mkdir -p $(B)/arm
	$(CC) $(CFLAGS) -c $< -o $@

$(B)/arm/mansion_data.o: $(GEN)/mansion_data.c src/arm/game.h
	@mkdir -p $(B)/arm
	$(CC) $(CFLAGS) -c $< -o $@

$(B)/arm/art.o: $(GEN)/art.c $(GEN)/art.h
	@mkdir -p $(B)/arm
	$(CC) $(CFLAGS) -c $< -o $@

$(B)/arm/boot.o: src/arm/boot.S
	@mkdir -p $(B)/arm
	$(CC) $(ARCH) -c $< -o $@

$(B)/arm.elf: $(ARM_OBJ) src/arm/link.ld
	$(CC) $(LDFLAGS) -T src/arm/link.ld -o $@ $(ARM_OBJ)
	$(SIZE) $@

$(ROM): src/6502/main.asm $(B)/arm.elf $(GEN)/layout.inc
	$(OBJCOPY) -O binary $(B)/arm.elf $(B)/armcode.bin
	$(DASM) $< -f3 $(DASMINC) -o$(B)/rom.tmp -l$(B)/rom.lst -s$(B)/rom.sym
	$(PY) tools/pad_rom.py $(B)/rom.tmp $@

run: $(ROM)
	$(STELLA) $(ROM)

clean:
	rm -rf $(B)
