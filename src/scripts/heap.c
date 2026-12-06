#include <stdint.h>
#include "heap.h"
#include "pmm.h"
#include "vmm.h"
#include "serial.h"

#define HEAP_ALIGN 16U

struct heap_block {
    size_t size;
    int free;
    struct heap_block *next;
    struct heap_block *prev;
};

static struct heap_block *heap_head = NULL;
static uint64_t heap_curr_virt = 0;

static size_t align_up(size_t val, size_t align) {
    return (val + align - 1) & ~(align - 1);
}

static int heap_grow(size_t min_bytes) {
    uint64_t *pml4 = vmm_get_kernel_pml4();
    if (!pml4 || heap_curr_virt == 0) {
        return -1;
    }

    size_t total_needed = align_up(min_bytes + sizeof(struct heap_block), PAGE_SIZE);
    size_t pages = total_needed / PAGE_SIZE;
    if (pages == 0) {
        pages = 1;
    }

    uint64_t region_start = heap_curr_virt;
    for (size_t i = 0; i < pages; i++) {
        uint64_t phys = pmm_alloc_page();
        if (phys == 0) {
            return -1;
        }
        if (vmm_map_page(pml4, heap_curr_virt, phys, PTE_RW | PTE_NO_EXEC) != 0) {
            pmm_free_page(phys);
            return -1;
        }
        heap_curr_virt += PAGE_SIZE;
    }

    struct heap_block *blk = (struct heap_block *)(uintptr_t)region_start;
    blk->size = pages * PAGE_SIZE - sizeof(struct heap_block);
    blk->free = 1;
    blk->next = NULL;
    blk->prev = NULL;

    if (!heap_head) {
        heap_head = blk;
    } else {
        struct heap_block *tail = heap_head;
        while (tail->next) {
            tail = tail->next;
        }
        tail->next = blk;
        blk->prev = tail;
        if (tail->free && ((uint8_t *)tail + sizeof(struct heap_block) + tail->size) == (uint8_t *)blk) {
            tail->size += sizeof(struct heap_block) + blk->size;
            tail->next = NULL;
        }
    }

    return 0;
}

void heap_init(uint64_t heap_start_virt, size_t initial_pages) {
    heap_head = NULL;
    heap_curr_virt = heap_start_virt & ~(PAGE_SIZE - 1);

    if (initial_pages == 0) {
        initial_pages = 16;
    }

    if (heap_grow(initial_pages * PAGE_SIZE) != 0) {
        kprintf("[ERR] Heap init failed\n");
        return;
    }

    kprintf("[OK] Heap initialized: base=%p, pages=%u\n",
            (void *)(uintptr_t)heap_start_virt, (uint32_t)initial_pages);
}

void *kmalloc(size_t size) {
    if (size == 0) {
        return NULL;
    }

    size_t req = align_up(size, HEAP_ALIGN);
    struct heap_block *curr = heap_head;

    while (curr) {
        if (curr->free && curr->size >= req) {
            if (curr->size >= req + sizeof(struct heap_block) + HEAP_ALIGN) {
                uint8_t *split_addr = (uint8_t *)curr + sizeof(struct heap_block) + req;
                struct heap_block *next_blk = (struct heap_block *)(uintptr_t)split_addr;
                next_blk->size = curr->size - req - sizeof(struct heap_block);
                next_blk->free = 1;
                next_blk->next = curr->next;
                next_blk->prev = curr;

                if (curr->next) {
                    curr->next->prev = next_blk;
                }
                curr->next = next_blk;
                curr->size = req;
            }
            curr->free = 0;
            return (uint8_t *)curr + sizeof(struct heap_block);
        }
        curr = curr->next;
    }

    if (heap_grow(req) != 0) {
        return NULL;
    }

    return kmalloc(size);
}

void kfree(void *ptr) {
    if (!ptr) {
        return;
    }

    struct heap_block *blk = (struct heap_block *)((uint8_t *)ptr - sizeof(struct heap_block));
    blk->free = 1;

    if (blk->next && blk->next->free &&
        ((uint8_t *)blk + sizeof(struct heap_block) + blk->size) == (uint8_t *)blk->next) {
        struct heap_block *nxt = blk->next;
        blk->size += sizeof(struct heap_block) + nxt->size;
        blk->next = nxt->next;
        if (nxt->next) {
            nxt->next->prev = blk;
        }
    }

    if (blk->prev && blk->prev->free &&
        ((uint8_t *)blk->prev + sizeof(struct heap_block) + blk->prev->size) == (uint8_t *)blk) {
        struct heap_block *prv = blk->prev;
        prv->size += sizeof(struct heap_block) + blk->size;
        prv->next = blk->next;
        if (blk->next) {
            blk->next->prev = prv;
        }
    }
}
