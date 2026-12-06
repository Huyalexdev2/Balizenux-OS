#include <stddef.h>
#include "vmm.h"
#include "pmm.h"
#include "serial.h"

static uint64_t *kernel_pml4_virt = NULL;
static uint64_t g_hhdm_offset = 0;

static inline uint64_t *phys_to_virt_ptr(uint64_t phys) {
    return (uint64_t *)(uintptr_t)(phys + g_hhdm_offset);
}

static inline void invlpg(uint64_t addr) {
    __asm__ volatile ("invlpg (%0)" : : "r"(addr) : "memory");
}

static uint64_t *get_or_alloc_table(uint64_t *table_virt, size_t index, uint64_t alloc_flags) {
    uint64_t entry = table_virt[index];
    if (entry & PTE_PRESENT) {
        if (entry & PTE_PS) {
            return NULL;
        }
        return phys_to_virt_ptr(entry & PTE_ADDR_MASK);
    }

    uint64_t new_phys = pmm_alloc_page();
    if (new_phys == 0) {
        return NULL;
    }

    uint64_t *new_virt = phys_to_virt_ptr(new_phys);
    for (size_t i = 0; i < 512; i++) {
        new_virt[i] = 0;
    }

    table_virt[index] = (new_phys & PTE_ADDR_MASK) | alloc_flags;
    return new_virt;
}

int vmm_map_page(uint64_t *pml4_virt, uint64_t virt_addr, uint64_t phys_addr, uint64_t flags) {
    if (!pml4_virt || g_hhdm_offset == 0) {
        return -1;
    }

    uint64_t v = virt_addr & ~(PAGE_SIZE - 1);
    uint64_t p = phys_addr & ~(PAGE_SIZE - 1);

    size_t pml4_idx = (v >> 39) & 0x1FF;
    size_t pdpt_idx = (v >> 30) & 0x1FF;
    size_t pd_idx   = (v >> 21) & 0x1FF;
    size_t pt_idx   = (v >> 12) & 0x1FF;

    uint64_t table_flags = PTE_PRESENT | PTE_RW;
    if (flags & PTE_USER) {
        table_flags |= PTE_USER;
    }

    uint64_t *pdpt_virt = get_or_alloc_table(pml4_virt, pml4_idx, table_flags);
    if (!pdpt_virt) return -1;

    uint64_t *pd_virt = get_or_alloc_table(pdpt_virt, pdpt_idx, table_flags);
    if (!pd_virt) return -1;

    uint64_t *pt_virt = get_or_alloc_table(pd_virt, pd_idx, table_flags);
    if (!pt_virt) return -1;

    pt_virt[pt_idx] = (p & PTE_ADDR_MASK) | (flags & ~PTE_ADDR_MASK) | PTE_PRESENT;
    invlpg(v);
    return 0;
}

void vmm_unmap_page(uint64_t *pml4_virt, uint64_t virt_addr) {
    if (!pml4_virt || g_hhdm_offset == 0) {
        return;
    }

    uint64_t v = virt_addr & ~(PAGE_SIZE - 1);
    size_t pml4_idx = (v >> 39) & 0x1FF;
    size_t pdpt_idx = (v >> 30) & 0x1FF;
    size_t pd_idx   = (v >> 21) & 0x1FF;
    size_t pt_idx   = (v >> 12) & 0x1FF;

    if (!(pml4_virt[pml4_idx] & PTE_PRESENT)) return;
    uint64_t *pdpt_virt = phys_to_virt_ptr(pml4_virt[pml4_idx] & PTE_ADDR_MASK);

    if (!(pdpt_virt[pdpt_idx] & PTE_PRESENT) || (pdpt_virt[pdpt_idx] & PTE_PS)) return;
    uint64_t *pd_virt = phys_to_virt_ptr(pdpt_virt[pdpt_idx] & PTE_ADDR_MASK);

    if (!(pd_virt[pd_idx] & PTE_PRESENT) || (pd_virt[pd_idx] & PTE_PS)) return;
    uint64_t *pt_virt = phys_to_virt_ptr(pd_virt[pd_idx] & PTE_ADDR_MASK);

    pt_virt[pt_idx] = 0;
    invlpg(v);
}

static uint64_t read_current_cr3_phys(void) {
    uint64_t cr3 = 0;
    __asm__ volatile ("mov %%cr3, %0" : "=r"(cr3));
    return cr3 & PTE_ADDR_MASK;
}

static uint64_t walk_virt_to_phys(uint64_t *pml4_virt, uint64_t virt_addr) {
    uint64_t v = virt_addr & ~(PAGE_SIZE - 1);
    size_t pml4_idx = (v >> 39) & 0x1FF;
    size_t pdpt_idx = (v >> 30) & 0x1FF;
    size_t pd_idx   = (v >> 21) & 0x1FF;
    size_t pt_idx   = (v >> 12) & 0x1FF;

    if (!(pml4_virt[pml4_idx] & PTE_PRESENT)) return 0;
    uint64_t e1 = pml4_virt[pml4_idx];
    if (e1 & PTE_PS) return 0;

    uint64_t *pdpt = phys_to_virt_ptr(e1 & PTE_ADDR_MASK);
    if (!(pdpt[pdpt_idx] & PTE_PRESENT)) return 0;
    uint64_t e2 = pdpt[pdpt_idx];
    if (e2 & PTE_PS) {
        return (e2 & 0x000FFFFFC0000000ULL) | (v & 0x3FFFFFFFULL);
    }

    uint64_t *pd = phys_to_virt_ptr(e2 & PTE_ADDR_MASK);
    if (!(pd[pd_idx] & PTE_PRESENT)) return 0;
    uint64_t e3 = pd[pd_idx];
    if (e3 & PTE_PS) {
        return (e3 & 0x000FFFFFFFE00000ULL) | (v & 0x1FFFFFULL);
    }

    uint64_t *pt = phys_to_virt_ptr(e3 & PTE_ADDR_MASK);
    if (!(pt[pt_idx] & PTE_PRESENT)) return 0;
    return pt[pt_idx] & PTE_ADDR_MASK;
}

void vmm_init(struct limine_memmap_response *memmap,
              uint64_t hhdm_offset,
              uint64_t kernel_phys_base,
              uint64_t kernel_virt_base) {
    if (!memmap || hhdm_offset == 0) {
        kprintf("[ERR] VMM: invalid memmap or HHDM\n");
        return;
    }

    g_hhdm_offset = hhdm_offset;

    uint64_t pml4_phys = pmm_alloc_page();
    if (pml4_phys == 0) {
        kprintf("[ERR] VMM: failed to alloc PML4\n");
        return;
    }

    kernel_pml4_virt = phys_to_virt_ptr(pml4_phys);
    for (size_t i = 0; i < 512; i++) {
        kernel_pml4_virt[i] = 0;
    }

    for (uint64_t i = 0; i < memmap->entry_count; i++) {
        struct limine_memmap_entry *e = memmap->entries[i];
        if (e->type != LIMINE_MEMMAP_USABLE &&
            e->type != LIMINE_MEMMAP_BOOTLOADER_RECLAIMABLE &&
            e->type != LIMINE_MEMMAP_KERNEL_AND_MODULES &&
            e->type != LIMINE_MEMMAP_ACPI_RECLAIMABLE &&
            e->type != LIMINE_MEMMAP_ACPI_NVS) {
            continue;
        }

        uint64_t start = e->base & ~(PAGE_SIZE - 1);
        uint64_t end = (e->base + e->length + PAGE_SIZE - 1) & ~(PAGE_SIZE - 1);
        for (uint64_t phys = start; phys < end; phys += PAGE_SIZE) {
            uint64_t virt = phys + g_hhdm_offset;
            if (vmm_map_page(kernel_pml4_virt, virt, phys, PTE_RW | PTE_NO_EXEC) != 0) {
                kprintf("[ERR] VMM: failed HHDM map at phys=%p\n", (void *)(uintptr_t)phys);
                return;
            }
        }
    }

    uint64_t k_phys = kernel_phys_base & ~(PAGE_SIZE - 1);
    uint64_t k_virt = kernel_virt_base & ~(PAGE_SIZE - 1);
    for (uint64_t off = 0; off < 4ULL * 1024ULL * 1024ULL; off += PAGE_SIZE) {
        if (vmm_map_page(kernel_pml4_virt, k_virt + off, k_phys + off, PTE_RW) != 0) {
            kprintf("[ERR] VMM: failed kernel map at virt=%p\n", (void *)(uintptr_t)(k_virt + off));
            return;
        }
    }

    uint64_t rsp_now = 0;
    __asm__ volatile ("mov %%rsp, %0" : "=r"(rsp_now));
    uint64_t *boot_pml4_virt = phys_to_virt_ptr(read_current_cr3_phys());
    for (int64_t delta = -4 * (int64_t)PAGE_SIZE; delta <= 2 * (int64_t)PAGE_SIZE; delta += (int64_t)PAGE_SIZE) {
        uint64_t stack_virt = (rsp_now + (uint64_t)delta) & ~(PAGE_SIZE - 1);
        uint64_t stack_phys = walk_virt_to_phys(boot_pml4_virt, stack_virt);
        if (stack_phys != 0) {
            vmm_map_page(kernel_pml4_virt, stack_virt, stack_phys, PTE_RW | PTE_NO_EXEC);
        }
    }

    __asm__ volatile ("mov %0, %%cr3" : : "r"(pml4_phys) : "memory");
    kprintf("[OK] VMM initialized: PML4=%p\n", (void *)(uintptr_t)pml4_phys);
}

uint64_t *vmm_get_kernel_pml4(void) {
    return kernel_pml4_virt;
}
