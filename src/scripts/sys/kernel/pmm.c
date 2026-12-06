#include "pmm.h"
#include "serial.h"
#include "string.h"

static uint8_t *bitmap = NULL;
static uint64_t bitmap_bytes = 0;
static uint64_t total_pages = 0;
static uint64_t free_pages = 0;
static uint64_t max_phys_addr = 0;
static uint64_t last_alloc_page = 0;
static uint64_t g_pmm_hhdm = 0;

static inline void bitmap_set(uint64_t page) {
    bitmap[page / 8] |= (uint8_t)(1U << (page % 8));
}

static inline void bitmap_clear(uint64_t page) {
    bitmap[page / 8] &= (uint8_t)~(1U << (page % 8));
}

static inline int bitmap_test(uint64_t page) {
    return (bitmap[page / 8] & (uint8_t)(1U << (page % 8))) != 0;
}

static void pmm_mark_range_used(uint64_t phys_start, uint64_t phys_end) {
    if (!bitmap || phys_end <= phys_start) {
        return;
    }
    uint64_t start_page = phys_start / PAGE_SIZE;
    uint64_t end_page = (phys_end + PAGE_SIZE - 1ULL) / PAGE_SIZE;
    if (end_page > total_pages) {
        end_page = total_pages;
    }
    for (uint64_t p = start_page; p < end_page; p++) {
        if (!bitmap_test(p)) {
            bitmap_set(p);
            free_pages--;
        }
    }
}

void pmm_init(const struct boot_info *bi) {
    if (!bi || bi->magic != BOOT_INFO_MAGIC || bi->mmap_count == 0 || bi->hhdm_offset == 0) {
        kprintf("[ERR] PMM: invalid boot_info\n");
        return;
    }

    g_pmm_hhdm = bi->hhdm_offset;
    max_phys_addr = 0;
    for (uint32_t i = 0; i < bi->mmap_count; i++) {
        const struct boot_mmap_entry *e = &bi->mmap[i];
        uint64_t top = e->base + e->length;
        if (e->type == BOOT_MMAP_USABLE && top > max_phys_addr) {
            max_phys_addr = top;
        }
    }

    if (max_phys_addr > 0x40000000ULL) {
        max_phys_addr = 0x40000000ULL;
    }

    total_pages = max_phys_addr / PAGE_SIZE;
    bitmap_bytes = (total_pages + 7ULL) / 8ULL;

    uint64_t min_safe_phys = 0x00100000ULL;
    if (bi->kernel_phys_base + bi->kernel_size > min_safe_phys) {
        min_safe_phys = (bi->kernel_phys_base + bi->kernel_size + PAGE_SIZE - 1ULL) & ~(PAGE_SIZE - 1ULL);
    }
    if (bi->initrd_size > 0 && bi->initrd_phys + bi->initrd_size > min_safe_phys) {
        min_safe_phys = (bi->initrd_phys + bi->initrd_size + PAGE_SIZE - 1ULL) & ~(PAGE_SIZE - 1ULL);
    }

    uint64_t bitmap_phys = 0;
    for (uint32_t i = 0; i < bi->mmap_count; i++) {
        const struct boot_mmap_entry *e = &bi->mmap[i];
        if (e->type != BOOT_MMAP_USABLE) {
            continue;
        }
        uint64_t start = e->base;
        if (start < min_safe_phys) {
            start = min_safe_phys;
        }
        uint64_t aligned = (start + PAGE_SIZE - 1ULL) & ~(PAGE_SIZE - 1ULL);
        uint64_t end = e->base + e->length;
        if (end > max_phys_addr) {
            end = max_phys_addr;
        }
        if (end > aligned && (end - aligned) >= bitmap_bytes) {
            bitmap_phys = aligned;
            break;
        }
    }

    if (bitmap_phys == 0) {
        kprintf("[ERR] PMM: no usable region for bitmap (%u bytes)\n", (uint32_t)bitmap_bytes);
        return;
    }

    bitmap = (uint8_t *)(uintptr_t)(bitmap_phys + g_pmm_hhdm);
    for (uint64_t i = 0; i < bitmap_bytes; i++) {
        bitmap[i] = 0xFF;
    }
    free_pages = 0;

    for (uint32_t i = 0; i < bi->mmap_count; i++) {
        const struct boot_mmap_entry *e = &bi->mmap[i];
        if (e->type != BOOT_MMAP_USABLE) {
            continue;
        }
        uint64_t start = (e->base + PAGE_SIZE - 1ULL) & ~(PAGE_SIZE - 1ULL);
        uint64_t end = (e->base + e->length) & ~(PAGE_SIZE - 1ULL);
        if (end > max_phys_addr) {
            end = max_phys_addr & ~(PAGE_SIZE - 1ULL);
        }
        for (uint64_t addr = start; addr < end; addr += PAGE_SIZE) {
            uint64_t page = addr / PAGE_SIZE;
            if (page < total_pages && bitmap_test(page)) {
                bitmap_clear(page);
                free_pages++;
            }
        }
    }

    pmm_mark_range_used(0ULL, 0x00100000ULL);
    if (bi->kernel_size > 0) {
        pmm_mark_range_used(bi->kernel_phys_base, bi->kernel_phys_base + bi->kernel_size);
    }
    if (bi->initrd_size > 0) {
        pmm_mark_range_used(bi->initrd_phys, bi->initrd_phys + bi->initrd_size);
    }
    pmm_mark_range_used(bitmap_phys, bitmap_phys + bitmap_bytes);

    last_alloc_page = (bitmap_phys + bitmap_bytes + PAGE_SIZE - 1ULL) / PAGE_SIZE;
    if (last_alloc_page >= total_pages) {
        last_alloc_page = 256;
    }
    kprintf("[OK] PMM initialized: free=%u pages, total=%u pages\n",
            (uint32_t)free_pages, (uint32_t)total_pages);
}

uint64_t pmm_alloc_page(void) {
    if (!bitmap || free_pages == 0) {
        return 0;
    }

    for (uint64_t offset = 0; offset < total_pages; offset++) {
        uint64_t page = (last_alloc_page + offset) % total_pages;
        if (!bitmap_test(page)) {
            bitmap_set(page);
            free_pages--;
            last_alloc_page = (page + 1) % total_pages;
            return page * PAGE_SIZE;
        }
    }

    return 0;
}

uint64_t pmm_alloc_zero_page(void) {
    uint64_t phys = pmm_alloc_page();
    if (phys != 0 && g_pmm_hhdm != 0) {
        memset((void *)(uintptr_t)(phys + g_pmm_hhdm), 0, PAGE_SIZE);
    }
    return phys;
}

void pmm_free_page(uint64_t phys_addr) {
    if (!bitmap || (phys_addr % PAGE_SIZE) != 0) {
        return;
    }

    uint64_t page = phys_addr / PAGE_SIZE;
    if (page < 256 || page >= total_pages || !bitmap_test(page)) {
        return;
    }

    bitmap_clear(page);
    free_pages++;
}

uint64_t pmm_get_free_pages(void) {
    return free_pages;
}

uint64_t pmm_get_total_pages(void) {
    return total_pages;
}
