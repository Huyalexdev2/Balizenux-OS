#ifndef BALIZENUX_BOOT_INFO_H
#define BALIZENUX_BOOT_INFO_H

#include <stdint.h>

#define BOOT_INFO_MAGIC 0x42414C495A454E58ULL
#define BOOT_MMAP_MAX   128U

#define BOOT_MMAP_USABLE                 1U
#define BOOT_MMAP_RESERVED               2U
#define BOOT_MMAP_ACPI_RECLAIMABLE       3U
#define BOOT_MMAP_ACPI_NVS               4U
#define BOOT_MMAP_BAD_MEMORY             5U
#define BOOT_MMAP_BOOTLOADER_RECLAIMABLE 6U
#define BOOT_MMAP_KERNEL_AND_MODULES     7U

struct boot_mmap_entry {
    uint64_t base;
    uint64_t length;
    uint32_t type;
    uint32_t acpi_attr;
} __attribute__((packed));

struct boot_info {
    uint64_t magic;
    uint64_t hhdm_offset;
    uint64_t kernel_phys_base;
    uint64_t kernel_virt_base;
    uint64_t kernel_size;
    uint64_t initrd_phys;
    uint64_t initrd_size;
    uint64_t rsdp_phys;
    uint64_t pml4_phys;
    uint32_t mmap_count;
    uint32_t reserved;
    struct boot_mmap_entry mmap[BOOT_MMAP_MAX];
} __attribute__((packed));

#endif
