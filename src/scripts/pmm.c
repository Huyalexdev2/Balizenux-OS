#include "pmm.h"
#include "serial.h"

static uint8_t *bitmap = NULL;
static uint64_t bitmap_bytes = 0;
static uint64_t total_pages = 0;
static uint64_t free_pages = 0;
static uint64_t max_phys_addr = 0;
static uint64_t last_alloc_page = 0;

static inline void bitmap_set(uint64_t page) {
    bitmap[page / 8] |= (uint8_t)(1U << (page % 8));
}

static inline void bitmap_clear(uint64_t page) {
    bitmap[page / 8] &= (uint8_t)~(1U << (page % 8));
}

static inline int bitmap_test(uint64_t page) {
    return (bitmap[page / 8] & (uint8_t)(1U << (page % 8))) != 0;
}

void pmm_init(struct limine_memmap_response *memmap, uint64_t hhdm_offset) {
    if (!memmap || memmap->entry_count == 0 || hhdm_offset == 0) {
        kprintf("[ERR] PMM: invalid memmap or HHDM\n");
        return;
    }

    max_phys_addr = 0;
    for (uint64_t i = 0; i < memmap->entry_count; i++) {
        struct limine_memmap_entry *e = memmap->entries[i];
        uint64_t top = e->base + e->length;
        if (top > max_phys_addr) {
            max_phys_addr = top;
        }
    }

    total_pages = max_phys_addr / PAGE_SIZE;
    bitmap_bytes = (total_pages + 7) / 8;

    uint64_t bitmap_phys = 0;
    for (uint64_t i = 0; i < memmap->entry_count; i++) {
        struct limine_memmap_entry *e = memmap->entries[i];
        if (e->type == LIMINE_MEMMAP_USABLE && e->length >= bitmap_bytes) {
            uint64_t aligned = (e->base + PAGE_SIZE - 1) & ~(PAGE_SIZE - 1);
            if (e->base + e->length > aligned && (e->base + e->length - aligned) >= bitmap_bytes) {
                bitmap_phys = aligned;
                break;
            }
        }
    }

    if (bitmap_phys == 0) {
        kprintf("[ERR] PMM: no usable region for bitmap (%u bytes)\n", (uint32_t)bitmap_bytes);
        return;
    }

    bitmap = (uint8_t *)(uintptr_t)(bitmap_phys + hhdm_offset);
    for (uint64_t i = 0; i < bitmap_bytes; i++) {
        bitmap[i] = 0xFF;
    }
    free_pages = 0;

    for (uint64_t i = 0; i < memmap->entry_count; i++) {
        struct limine_memmap_entry *e = memmap->entries[i];
        if (e->type != LIMINE_MEMMAP_USABLE) {
            continue;
        }

        uint64_t start = (e->base + PAGE_SIZE - 1) & ~(PAGE_SIZE - 1);
        uint64_t end = (e->base + e->length) & ~(PAGE_SIZE - 1);
        for (uint64_t addr = start; addr < end; addr += PAGE_SIZE) {
            uint64_t page = addr / PAGE_SIZE;
            if (page < total_pages && bitmap_test(page)) {
                bitmap_clear(page);
                free_pages++;
            }
        }
    }

    uint64_t bm_start_page = bitmap_phys / PAGE_SIZE;
    uint64_t bm_end_page = (bitmap_phys + bitmap_bytes + PAGE_SIZE - 1) / PAGE_SIZE;
    for (uint64_t p = bm_start_page; p < bm_end_page && p < total_pages; p++) {
        if (!bitmap_test(p)) {
            bitmap_set(p);
            free_pages--;
        }
    }

    last_alloc_page = bm_end_page;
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

void pmm_free_page(uint64_t phys_addr) {
    if (!bitmap || (phys_addr % PAGE_SIZE) != 0) {
        return;
    }

    uint64_t page = phys_addr / PAGE_SIZE;
    if (page >= total_pages || !bitmap_test(page)) {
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
