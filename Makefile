TARGET      := build/balizenux.iso
KERNEL_ELF  := build/xmize.elf
INITRD_IMG  := build/initrd.iso
STAGE1_BIN  := build/boot/stage1.bin
STAGE2_BIN  := build/boot/stage2.bin
STAGE2_ELF  := build/boot/stage2.elf
BUILD_DIR   := build
ROOTFS_SRC  := src/rootfs

USERLAND_DIR := src/scripts/sys/OS/userland
USER_LD      := $(USERLAND_DIR)/user.ld
USER_CRT0    := src/asm/x86_64/user/crt0.S
BASH_ELF     := build/userland/bin/bash
INITRD_ROOT  := build/userland

USER_LIBC_SRCS := $(wildcard src/libc/*.c)
USER_LIBC_OBJS := $(patsubst src/libc/%.c,$(BUILD_DIR)/userland/libc/%.o,$(USER_LIBC_SRCS))
USER_CRT0_OBJ  := $(BUILD_DIR)/userland/crt0.o

BASH_SRCS      := $(wildcard $(USERLAND_DIR)/bash/*.c)
BASH_OBJS      := $(patsubst $(USERLAND_DIR)/bash/%.c,$(BUILD_DIR)/userland/bash/%.o,$(BASH_SRCS))
COREUTILS_SRCS := $(wildcard $(USERLAND_DIR)/coreutils/*.c)
COREUTILS_ELFS := $(patsubst $(USERLAND_DIR)/coreutils/%.c,build/userland/bin/%,$(COREUTILS_SRCS))
TOOLCHAIN_BINS := $(filter-out as make cc_pp,$(patsubst $(USERLAND_DIR)/toolchain/%.c,%,$(wildcard $(USERLAND_DIR)/toolchain/*.c)))
TOOLCHAIN_ELFS := $(patsubst %,build/userland/bin/%,$(TOOLCHAIN_BINS))
VI_SRCS        := $(wildcard $(USERLAND_DIR)/vi/*.c)
VI_OBJS        := $(patsubst $(USERLAND_DIR)/vi/%.c,$(BUILD_DIR)/userland/vi/%.o,$(VI_SRCS))
VI_ELF         := $(if $(VI_SRCS),build/userland/bin/vi,)

USER_CCFLAGS := -m64 -ffreestanding -nostdinc -fno-stack-protector -fno-pic -fno-pie -mno-red-zone -no-pie -Wall -Wextra -Werror \
	-Isrc/includes \
	-Isrc/includes/sys/OS \
	-Isrc/includes/sys/kernel \
	-I$(USERLAND_DIR) \
	-I$(USERLAND_DIR)/bash \
	-Isrc/includes/sys/OS/userland \
	-Isrc/libc/includes \
	-isystem $(shell $(CC) -print-file-name=include)

USER_LDFLAGS := -m elf_x86_64 -nostdlib -static -no-pie -z max-page-size=0x1000 -T $(USER_LD)

NASM    := nasm
CC      := gcc
AS      := gcc
LD      := ld
OBJCOPY := objcopy

NASMFLAGS := -f bin
ASFLAGS   := -m64 -ffreestanding -fno-pic -fno-pie -c
CFLAGS    := -m64 -march=x86-64 -mcmodel=kernel -ffreestanding -nostdinc \
	-fno-stack-protector -fno-pic -fno-pie -mno-red-zone -mno-mmx \
	-mno-sse -mno-sse2 -Wall -Wextra -Werror \
	-Isrc/includes -Isrc/includes/sys/OS -Isrc/includes/sys/kernel \
	-Isrc/includes/bootloader -Isrc/libc/includes \
	-isystem $(shell $(CC) -print-file-name=include)
STAGE2_CFLAGS := -m32 -march=i686 -ffreestanding -nostdinc \
	-fno-stack-protector -fno-pic -fno-pie -mno-mmx \
	-mno-sse -mno-sse2 -Wall -Wextra -Werror \
	-Isrc/includes -Isrc/includes/sys/OS -Isrc/includes/sys/kernel \
	-Isrc/includes/bootloader -Isrc/libc/includes \
	-isystem $(shell $(CC) -m32 -print-file-name=include)
LDFLAGS   := -m elf_x86_64 -nostdlib -static -z max-page-size=0x1000 -T linker.ld

C_SRCS   := $(wildcard src/scripts/sys/kernel/*.c) \
	$(wildcard src/scripts/sys/OS/*.c) \
	$(wildcard src/libc/*.c)
ASM_SRCS := src/asm/x86_64/abi_x86_64.S \
	src/asm/x86_64/arch.S \
	src/asm/x86_64/entry.S \
	src/asm/x86_64/isr.S \
	src/asm/x86_64/ring3.S \
	src/asm/x86_64/switch.S \
	src/asm/x86_64/syscall.S
OBJS     := $(patsubst %.c,$(BUILD_DIR)/%.o,$(C_SRCS)) \
	$(patsubst %.S,$(BUILD_DIR)/%.o,$(ASM_SRCS))

STAGE2_C_SRC := src/scripts/bootloader/stage2.c
STAGE2_LD    := src/scripts/bootloader/stage2.ld
MKIMAGE_PY   := src/scripts/bootloader/mkimage.py

.PHONY: all run clean

all: $(TARGET)

$(STAGE1_BIN): src/asm/x86_64/boot/stage1.asm
	@mkdir -p $(dir $@)
	$(NASM) $(NASMFLAGS) $< -o $@

$(BUILD_DIR)/boot/stage2_entry.o: src/asm/x86_64/boot/stage2_entry.asm
	@mkdir -p $(dir $@)
	$(NASM) -f elf32 $< -o $@

$(BUILD_DIR)/boot/stage2.o: $(STAGE2_C_SRC)
	@mkdir -p $(dir $@)
	$(CC) $(STAGE2_CFLAGS) -c $< -o $@

$(STAGE2_ELF): $(BUILD_DIR)/boot/stage2_entry.o $(BUILD_DIR)/boot/stage2.o $(STAGE2_LD)
	$(LD) -m elf_i386 -nostdlib -static -T $(STAGE2_LD) $(BUILD_DIR)/boot/stage2_entry.o $(BUILD_DIR)/boot/stage2.o -o $@

$(STAGE2_BIN): $(STAGE2_ELF)
	$(OBJCOPY) -O binary $< $@

$(BUILD_DIR)/%.o: %.c
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) -c $< -o $@

$(BUILD_DIR)/%.o: %.S
	@mkdir -p $(dir $@)
	$(AS) $(ASFLAGS) $< -o $@

$(USER_CRT0_OBJ): $(USER_CRT0)
	@mkdir -p $(dir $@)
	$(AS) -m64 -ffreestanding -fno-pic -fno-pie -c $< -o $@

$(BUILD_DIR)/userland/libc/%.o: src/libc/%.c
	@mkdir -p $(dir $@)
	$(CC) $(USER_CCFLAGS) -c $< -o $@

$(BUILD_DIR)/userland/bash/%.o: $(USERLAND_DIR)/bash/%.c
	@mkdir -p $(dir $@)
	$(CC) $(USER_CCFLAGS) -c $< -o $@

$(KERNEL_ELF): $(OBJS) linker.ld
	@mkdir -p $(dir $@)
	$(LD) $(LDFLAGS) $(OBJS) -o $@

$(BASH_ELF): $(USER_CRT0_OBJ) $(BASH_OBJS) $(USER_LIBC_OBJS) $(USER_LD)
	@mkdir -p $(dir $@)
	$(LD) $(USER_LDFLAGS) $(USER_CRT0_OBJ) $(BASH_OBJS) $(USER_LIBC_OBJS) -o $@
	@chmod +x $@

build/userland/bin/%: $(USER_CRT0_OBJ) $(USER_LIBC_OBJS) $(USERLAND_DIR)/coreutils/%.c $(USER_LD)
	@mkdir -p $(dir $@) $(BUILD_DIR)/userland/coreutils
	$(CC) $(USER_CCFLAGS) -c $(USERLAND_DIR)/coreutils/$*.c -o $(BUILD_DIR)/userland/coreutils/$*.o
	$(LD) $(USER_LDFLAGS) $(USER_CRT0_OBJ) $(BUILD_DIR)/userland/coreutils/$*.o $(USER_LIBC_OBJS) -o $@
	@chmod +x $@

build/userland/bin/%: $(USER_CRT0_OBJ) $(USER_LIBC_OBJS) $(USERLAND_DIR)/toolchain/%.c $(USER_LD)
	@mkdir -p $(dir $@) $(BUILD_DIR)/userland/toolchain
	$(CC) $(USER_CCFLAGS) -c $(USERLAND_DIR)/toolchain/$*.c -o $(BUILD_DIR)/userland/toolchain/$*.o
	$(LD) $(USER_LDFLAGS) $(USER_CRT0_OBJ) $(BUILD_DIR)/userland/toolchain/$*.o $(USER_LIBC_OBJS) -o $@
	@chmod +x $@

ifneq ($(VI_SRCS),)
$(BUILD_DIR)/userland/vi/%.o: $(USERLAND_DIR)/vi/%.c
	@mkdir -p $(dir $@)
	$(CC) $(USER_CCFLAGS) -c $< -o $@

build/userland/bin/vi: $(USER_CRT0_OBJ) $(VI_OBJS) $(USER_LIBC_OBJS) $(USER_LD)
	@mkdir -p $(dir $@)
	$(LD) $(USER_LDFLAGS) $(USER_CRT0_OBJ) $(VI_OBJS) $(USER_LIBC_OBJS) -o $@
	@chmod +x $@
endif

$(INITRD_IMG): $(BASH_ELF) $(COREUTILS_ELFS) $(TOOLCHAIN_ELFS) $(VI_ELF)
	@mkdir -p $(dir $@) $(INITRD_ROOT)
	@if [ -d "$(ROOTFS_SRC)" ]; then cp -r $(ROOTFS_SRC)/. $(INITRD_ROOT)/; fi
	tar -cf $@ -C $(INITRD_ROOT) .

$(TARGET): $(STAGE1_BIN) $(STAGE2_BIN) $(KERNEL_ELF) $(INITRD_IMG) $(MKIMAGE_PY)
	@mkdir -p $(dir $@)
	python3 $(MKIMAGE_PY) $(STAGE1_BIN) $(STAGE2_BIN) $(KERNEL_ELF) $(INITRD_IMG) $@

run: $(TARGET)
	qemu-system-x86_64 -drive file=$(TARGET),format=raw -m 512M -nographic -no-reboot

clean:
	rm -rf $(BUILD_DIR)