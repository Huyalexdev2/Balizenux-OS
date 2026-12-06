#include <stdint.h>
#include <stddef.h>
#include "boot_info.h"

#define STAGE2_MAGIC     0x425A5332U
#define HHDM_OFFSET      0xFFFF800000000000ULL
#define KERNEL_ELF_TMP   0x00200000U
#define KERNEL_PHYS_BASE 0x00400000U
#define KERNEL_VIRT_BASE 0xFFFFFFFF80000000ULL
#define INITRD_PHYS_BASE 0x01000000U
#define BOOT_INFO_PHYS   0x00060000U
#define PT_BASE_PHYS     0x00070000U
#define RM_BOUNCE_BUF    0x00020000U

#define PT_LOAD 1U

typedef uint32_t s2_addr_t;

struct stage2_header {
    uint32_t magic;
    uint32_t kernel_lba;
    uint32_t kernel_sectors;
    uint32_t initrd_lba;
    uint32_t initrd_sectors;
    uint32_t initrd_bytes;
} __attribute__((packed));

struct elf64_ehdr {
    uint8_t  e_ident[16];
    uint16_t e_type;
    uint16_t e_machine;
    uint32_t e_version;
    uint64_t e_entry;
    uint64_t e_phoff;
    uint64_t e_shoff;
    uint32_t e_flags;
    uint16_t e_ehsize;
    uint16_t e_phentsize;
    uint16_t e_phnum;
    uint16_t e_shentsize;
    uint16_t e_shnum;
    uint16_t e_shstrndx;
} __attribute__((packed));

struct elf64_phdr {
    uint32_t p_type;
    uint32_t p_flags;
    uint64_t p_offset;
    uint64_t p_vaddr;
    uint64_t p_paddr;
    uint64_t p_filesz;
    uint64_t p_memsz;
    uint64_t p_align;
} __attribute__((packed));

struct rsdp_desc {
    char     signature[8];
    uint8_t  checksum;
    char     oem_id[6];
    uint8_t  revision;
    uint32_t rsdt_addr;
    uint32_t length;
    uint64_t xsdt_addr;
    uint8_t  ext_checksum;
    uint8_t  reserved[3];
} __attribute__((packed));

extern struct stage2_header stage2_hdr;
extern uint32_t bios_read_sectors_rm(uint32_t lba, uint32_t count, uint32_t buf_low);
extern void stage2_enter_long_mode(uint64_t entry, uint64_t pml4_phys, uint64_t boot_info_virt) __attribute__((noreturn));

static inline void *s2_to_ptr(s2_addr_t addr) {
    return (void *)(s2_addr_t)addr;
}

static inline const void *s2_to_cptr(s2_addr_t addr) {
    return (const void *)(s2_addr_t)addr;
}

static inline uint64_t s2_ptr_to_u64(const void *ptr) {
    return (uint64_t)(s2_addr_t)ptr;
}

static inline uint8_t inb32(uint16_t port) {
    uint8_t v;
    __asm__ volatile ("inb %1, %0" : "=a"(v) : "Nd"(port));
    return v;
}

static inline void outb32(uint16_t port, uint8_t val) {
    __asm__ volatile ("outb %0, %1" : : "a"(val), "Nd"(port));
}

static inline uint16_t inw32(uint16_t port) {
    uint16_t v;
    __asm__ volatile ("inw %1, %0" : "=a"(v) : "Nd"(port));
    return v;
}

static void s2_serial_init(void) {
    outb32(0x3F8 + 1, 0x00);
    outb32(0x3F8 + 3, 0x80);
    outb32(0x3F8 + 0, 0x03);
    outb32(0x3F8 + 1, 0x00);
    outb32(0x3F8 + 3, 0x03);
    outb32(0x3F8 + 2, 0x07);
    outb32(0x3F8 + 4, 0x0B);
}

static void s2_putc(char c) {
    if (c == '\n') {
        while ((inb32(0x3F8 + 5) & 0x20) == 0) {}
        outb32(0x3F8, '\r');
    }
    while ((inb32(0x3F8 + 5) & 0x20) == 0) {}
    outb32(0x3F8, (uint8_t)c);
}

static void s2_puts(const char *s) {
    while (*s) {
        s2_putc(*s++);
    }
}

static void s2_memset(void *dst, uint8_t val, size_t n) {
    uint8_t *d = (uint8_t *)dst;
    for (size_t i = 0; i < n; i++) {
        d[i] = val;
    }
}

static void s2_memcpy(void *dst, const void *src, size_t n) {
    uint8_t *d = (uint8_t *)dst;
    const uint8_t *s = (const uint8_t *)src;
    for (size_t i = 0; i < n; i++) {
        d[i] = s[i];
    }
}

static int ata_wait_not_bsy(void) {
    for (uint32_t i = 0; i < 1000000U; i++) {
        uint8_t st = inb32(0x1F7);
        if ((st & 0x80) == 0) {
            return 0;
        }
    }
    return -1;
}

static int ata_wait_drq(void) {
    for (uint32_t i = 0; i < 1000000U; i++) {
        uint8_t st = inb32(0x1F7);
        if (st & 0x01) {
            return -1;
        }
        if ((st & 0x80) == 0 && (st & 0x08) != 0) {
            return 0;
        }
    }
    return -1;
}

static int ata_read_sectors_pio(uint32_t lba, uint32_t count, void *dst) {
    uint8_t *out = (uint8_t *)dst;
    while (count > 0) {
        uint32_t chunk = count > 128U ? 128U : count;
        if (ata_wait_not_bsy() != 0) {
            return -1;
        }
        outb32(0x1F6, (uint8_t)(0xE0U | ((lba >> 24) & 0x0FU)));
        outb32(0x1F2, (uint8_t)chunk);
        outb32(0x1F3, (uint8_t)(lba & 0xFFU));
        outb32(0x1F4, (uint8_t)((lba >> 8) & 0xFFU));
        outb32(0x1F5, (uint8_t)((lba >> 16) & 0xFFU));
        outb32(0x1F7, 0x20);

        for (uint32_t s = 0; s < chunk; s++) {
            if (ata_wait_drq() != 0) {
                return -1;
            }
            uint16_t *wout = (uint16_t *)(out + s * 512U);
            for (uint32_t w = 0; w < 256U; w++) {
                wout[w] = inw32(0x1F0);
            }
        }
        lba += chunk;
        count -= chunk;
        out += chunk * 512U;
    }
    return 0;
}

static int use_ata_pio = 0;

static void detect_disk_mode(void) {
    uint32_t boot_drive = *(volatile uint32_t *)s2_to_cptr(0x5004U);
    if (boot_drive != 0x80U) {
        use_ata_pio = 0;
        return;
    }
    outb32(0x1F6, 0xA0);
    if (inb32(0x1F7) == 0xFF || inb32(0x1F7) == 0x00) {
        use_ata_pio = 0;
        return;
    }
    uint8_t probe[512];
    if (ata_read_sectors_pio(1, 1, probe) == 0) {
        uint32_t sig = *(uint32_t *)(probe + 8);
        if (sig == STAGE2_MAGIC) {
            use_ata_pio = 1;
            return;
        }
    }
    use_ata_pio = 0;
}

static int disk_read(uint32_t lba, uint32_t count, void *dst) {
    if (use_ata_pio) {
        return ata_read_sectors_pio(lba, count, dst);
    }
    uint8_t *out = (uint8_t *)dst;
    while (count > 0) {
        uint32_t chunk = count > 32U ? 32U : count;
        if (bios_read_sectors_rm(lba, chunk, RM_BOUNCE_BUF) != 0) {
            return -1;
        }
        s2_memcpy(out, s2_to_cptr(RM_BOUNCE_BUF), chunk * 512U);
        lba += chunk;
        count -= chunk;
        out += chunk * 512U;
    }
    return 0;
}

static int check_rsdp(uint32_t addr) {
    const struct rsdp_desc *r = (const struct rsdp_desc *)s2_to_cptr(addr);
    const char *sig = "RSD PTR ";
    for (int i = 0; i < 8; i++) {
        if (r->signature[i] != sig[i]) {
            return 0;
        }
    }
    uint8_t sum = 0;
    const uint8_t *b = (const uint8_t *)s2_to_cptr(addr);
    for (int i = 0; i < 20; i++) {
        sum = (uint8_t)(sum + b[i]);
    }
    if (sum != 0) {
        return 0;
    }
    if (r->revision >= 2 && r->length >= 36) {
        uint8_t esum = 0;
        for (uint32_t i = 0; i < r->length && i < 64; i++) {
            esum = (uint8_t)(esum + b[i]);
        }
        if (esum != 0) {
            return 0;
        }
    }
    return 1;
}

static uint64_t find_rsdp(void) {
    uint16_t ebda_seg = *(volatile uint16_t *)s2_to_cptr(0x040EU);
    uint32_t ebda = ((uint32_t)ebda_seg) << 4;
    if (ebda >= 0x80000U && ebda < 0xA0000U) {
        for (uint32_t addr = ebda; addr + 32U <= ebda + 1024U; addr += 16U) {
            if (check_rsdp(addr)) {
                return (uint64_t)addr;
            }
        }
    }
    for (uint32_t addr = 0xE0000U; addr < 0x100000U; addr += 16U) {
        if (check_rsdp(addr)) {
            return (uint64_t)addr;
        }
    }
    return 0;
}

static void setup_paging(void) {
    uint64_t *pml4      = (uint64_t *)s2_to_ptr(PT_BASE_PHYS + 0x0000U);
    uint64_t *pdpt_low  = (uint64_t *)s2_to_ptr(PT_BASE_PHYS + 0x1000U);
    uint64_t *pd_low    = (uint64_t *)s2_to_ptr(PT_BASE_PHYS + 0x2000U);
    uint64_t *pdpt_hhdm = (uint64_t *)s2_to_ptr(PT_BASE_PHYS + 0x3000U);
    uint64_t *pdpt_kern = (uint64_t *)s2_to_ptr(PT_BASE_PHYS + 0x4000U);
    uint64_t *pd_kern   = (uint64_t *)s2_to_ptr(PT_BASE_PHYS + 0x5000U);

    s2_memset(pml4, 0, 6U * 4096U);

    for (uint64_t i = 0; i < 512ULL; i++) {
        pd_low[i] = (i << 21) | 0x83ULL;
    }

    pdpt_low[0] = s2_ptr_to_u64(pd_low) | 0x03ULL;
    pml4[0] = s2_ptr_to_u64(pdpt_low) | 0x03ULL;

    pdpt_hhdm[0] = s2_ptr_to_u64(pd_low) | 0x03ULL;
    pml4[256] = s2_ptr_to_u64(pdpt_hhdm) | 0x03ULL;

    for (uint64_t i = 0; i < 16ULL; i++) {
        pd_kern[i] = ((uint64_t)KERNEL_PHYS_BASE + (i << 21)) | 0x83ULL;
    }
    pdpt_kern[510] = s2_ptr_to_u64(pd_kern) | 0x03ULL;
    pml4[511] = s2_ptr_to_u64(pdpt_kern) | 0x03ULL;
}

void stage2_main(void) {
    s2_serial_init();
    s2_puts("\n");

    if (stage2_hdr.magic != STAGE2_MAGIC) {
        s2_puts("[BOOT] Invalid Stage 2 header\n");
        return;
    }

    detect_disk_mode();
    if (use_ata_pio) {
        s2_puts("[BOOT] Disk mode: ATA PIO\n");
    } else {
        s2_puts("[BOOT] Disk mode: BIOS INT 13h\n");
    }

    if (disk_read(stage2_hdr.kernel_lba, stage2_hdr.kernel_sectors, s2_to_ptr(KERNEL_ELF_TMP)) != 0) {
        s2_puts("[BOOT] Failed reading kernel\n");
        return;
    }

    const struct elf64_ehdr *eh = (const struct elf64_ehdr *)s2_to_cptr(KERNEL_ELF_TMP);
    if (eh->e_ident[0] != 0x7F || eh->e_ident[1] != 'E' ||
        eh->e_ident[2] != 'L' || eh->e_ident[3] != 'F') {
        s2_puts("[BOOT] Invalid kernel ELF64 magic\n");
        return;
    }

    const struct elf64_phdr *ph = (const struct elf64_phdr *)s2_to_cptr(KERNEL_ELF_TMP + (uint32_t)eh->e_phoff);
    uint32_t max_end = KERNEL_PHYS_BASE;

    for (uint16_t i = 0; i < eh->e_phnum; i++) {
        if (ph[i].p_type != PT_LOAD) {
            continue;
        }
        uint32_t offset_from_base = (uint32_t)(ph[i].p_vaddr - KERNEL_VIRT_BASE);
        uint32_t dest_phys = KERNEL_PHYS_BASE + offset_from_base;
        size_t filesz = (size_t)ph[i].p_filesz;
        size_t memsz = (size_t)ph[i].p_memsz;

        if (filesz > 0) {
            s2_memcpy(s2_to_ptr(dest_phys), s2_to_cptr(KERNEL_ELF_TMP + (uint32_t)ph[i].p_offset), filesz);
        }
        if (memsz > filesz) {
            s2_memset(s2_to_ptr(dest_phys + (uint32_t)filesz), 0, memsz - filesz);
        }
        if (dest_phys + (uint32_t)memsz > max_end) {
            max_end = dest_phys + (uint32_t)memsz;
        }
    }

    uint32_t initrd_phys = INITRD_PHYS_BASE;
    if (stage2_hdr.initrd_sectors > 0) {
        if (disk_read(stage2_hdr.initrd_lba, stage2_hdr.initrd_sectors, s2_to_ptr(initrd_phys)) != 0) {
            s2_puts("[BOOT] Failed reading initrd\n");
            return;
        }
    }

    struct boot_info *bi = (struct boot_info *)s2_to_ptr(BOOT_INFO_PHYS);
    s2_memset(bi, 0, sizeof(*bi));
    bi->magic = BOOT_INFO_MAGIC;
    bi->hhdm_offset = HHDM_OFFSET;
    bi->kernel_phys_base = KERNEL_PHYS_BASE;
    bi->kernel_virt_base = KERNEL_VIRT_BASE;
    bi->kernel_size = (uint64_t)(((max_end - KERNEL_PHYS_BASE) + 4095U) & ~4095U);
    bi->initrd_phys = initrd_phys;
    bi->initrd_size = stage2_hdr.initrd_bytes;
    bi->rsdp_phys = find_rsdp();
    bi->pml4_phys = PT_BASE_PHYS;

    uint32_t e820_count = *(volatile uint32_t *)s2_to_cptr(0x5000U);
    if (e820_count > BOOT_MMAP_MAX) {
        e820_count = BOOT_MMAP_MAX;
    }
    const struct boot_mmap_entry *e820 = (const struct boot_mmap_entry *)s2_to_cptr(0x5010U);
    bi->mmap_count = e820_count;
    for (uint32_t i = 0; i < e820_count; i++) {
        bi->mmap[i] = e820[i];
    }

    setup_paging();

    s2_puts("[BOOT] Entering 64-bit long mode...\n");
    stage2_enter_long_mode(eh->e_entry, PT_BASE_PHYS, HHDM_OFFSET + (uint64_t)BOOT_INFO_PHYS);
}