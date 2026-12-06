TARGET      := balizenux.elf
ISO         := balizenux.iso
BUILD_DIR   := build
LIMINE_VER  := v8.x-binary
LIMINE_DIR  := limine
LIMINE_HDR  := third_party/limine.h

CC      := gcc
AS      := gcc
LD      := ld
GCC_INC := $(shell $(CC) $(CFLAGS) -print-file-name=include)
ASFLAGS := -m64 -ffreestanding -fno-pic -fno-pie -c
CFLAGS  := -m64 -march=x86-64 -mcmodel=kernel -ffreestanding -nostdinc \
           -fno-stack-protector -fno-pic -fno-pie -mno-red-zone -mno-mmx \
           -mno-sse -mno-sse2 -Wall -Wextra -Werror -Ithird_party \
           -Isrc/includes -Isrc/libc/includes \
           -isystem $(shell $(CC) -print-file-name=include)
LDFLAGS := -m elf_x86_64 -nostdlib -static -z max-page-size=0x1000 -T linker.ld

C_SRCS   := src/main.c src/scripts/power.c src/scripts/gdt.c src/scripts/idt.c src/scripts/irq.c src/scripts/serial.c src/scripts/pmm.c src/scripts/vmm.c src/scripts/heap.c src/scripts/sched.c src/scripts/syscall.c src/scripts/vfs.c src/libc/stdio.c src/libc/stdlib.c src/libc/string.c src/libc/unistd.c
ASM_SRCS := src/asm/x86_64/arch.S src/asm/x86_64/isr.S src/asm/x86_64/switch.S src/asm/x86_64/syscall.S src/asm/x86_64/abi_x86_64.S
OBJS     := $(patsubst %.c,$(BUILD_DIR)/%.o,$(C_SRCS)) \
            $(patsubst %.S,$(BUILD_DIR)/%.o,$(ASM_SRCS))

.PHONY: all run clean fetch-limine

all: $(ISO)

fetch-limine:
	@mkdir -p third_party
	@if [ ! -f "$(LIMINE_HDR)" ]; then \
		curl -fsSL "https://raw.githubusercontent.com/limine-bootloader/limine/$(LIMINE_VER)/limine.h" -o "$(LIMINE_HDR)"; \
	fi
	@if [ ! -d "$(LIMINE_DIR)" ]; then \
		git clone --depth=1 --branch="$(LIMINE_VER)" https://github.com/limine-bootloader/limine.git "$(LIMINE_DIR)"; \
	fi

$(BUILD_DIR)/%.o: %.c | fetch-limine
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) -c $< -o $@

$(BUILD_DIR)/%.o: %.S
	@mkdir -p $(dir $@)
	$(AS) $(ASFLAGS) $< -o $@

$(TARGET): $(OBJS) linker.ld
	$(LD) $(LDFLAGS) $(OBJS) -o $@

$(ISO): $(TARGET) limine.conf | fetch-limine
	@rm -rf iso_root
	@mkdir -p iso_root/boot iso_root/EFI/BOOT
	@cp $(TARGET) iso_root/boot/
	@cp limine.conf iso_root/boot/limine.conf
	@cp $(LIMINE_DIR)/limine-bios.sys $(LIMINE_DIR)/limine-bios-cd.bin $(LIMINE_DIR)/limine-uefi-cd.bin iso_root/boot/
	@cp $(LIMINE_DIR)/BOOTX64.EFI iso_root/EFI/BOOT/BOOTX64.EFI
	@xorriso -as mkisofs -b boot/limine-bios-cd.bin \
		-no-emul-boot -boot-load-size 4 -boot-info-table \
		--efi-boot boot/limine-uefi-cd.bin \
		-efi-boot-part --efi-boot-image --protective-msdos-label \
		iso_root -o $(ISO)
	@-$(LIMINE_DIR)/limine bios-install $(ISO) 2>/dev/null || true

run: $(ISO)
	@cp /usr/share/edk2/x64/OVMF_VARS.4m.fd /tmp/ovmf_vars.fd
	qemu-system-x86_64 \
		-drive if=pflash,format=raw,readonly=on,file=/usr/share/edk2/x64/OVMF_CODE.4m.fd \
		-drive if=pflash,format=raw,file=/tmp/ovmf_vars.fd \
		-m 256M -cdrom $(ISO) -serial stdio -display none -no-reboot

clean:
	rm -rf $(BUILD_DIR) $(TARGET) $(ISO) iso_root
