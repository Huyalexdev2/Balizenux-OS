#include <stddef.h>
#include "vmm.h"
#include "pmm.h"
#include "serial.h"
#include "string.h"

static uint64_t *kernel_pml4_virt = NULL;
static uint64_t kernel_pml4_phys = 0;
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
        if ((alloc_flags & PTE_USER) && !(entry & PTE_USER)) {
            table_virt[index] |= PTE_USER;
        }
        return phys_to_virt_ptr(entry & PTE_ADDR_MASK);
    }

    uint64_t new_phys = pmm_alloc_zero_page();
    if (new_phys == 0) {
        return NULL;
    }

    uint64_t *new_virt = phys_to_virt_ptr(new_phys);
    table_virt[index] = (new_phys & PTE_ADDR_MASK) | alloc_flags;
    return new_virt;
}

int vmm_map_page(uint64_t *pml4_virt, uint64_t virt_addr, uint64_t phys_addr, uint64_t flags) {
    if (!pml4_virt || g_hhdm_offset == 0) {
        return -1;
    }

    uint64_t v = virt_addr & ~(PAGE_SIZE - 1ULL);
    uint64_t p = phys_addr & ~(PAGE_SIZE - 1ULL);

    size_t pml4_idx = (v >> 39) & 0x1FFU;
    size_t pdpt_idx = (v >> 30) & 0x1FFU;
    size_t pd_idx   = (v >> 21) & 0x1FFU;
    size_t pt_idx   = (v >> 12) & 0x1FFU;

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

    uint64_t v = virt_addr & ~(PAGE_SIZE - 1ULL);
    size_t pml4_idx = (v >> 39) & 0x1FFU;
    size_t pdpt_idx = (v >> 30) & 0x1FFU;
    size_t pd_idx   = (v >> 21) & 0x1FFU;
    size_t pt_idx   = (v >> 12) & 0x1FFU;

    if (!(pml4_virt[pml4_idx] & PTE_PRESENT)) return;
    uint64_t *pdpt_virt = phys_to_virt_ptr(pml4_virt[pml4_idx] & PTE_ADDR_MASK);

    if (!(pdpt_virt[pdpt_idx] & PTE_PRESENT) || (pdpt_virt[pdpt_idx] & PTE_PS)) return;
    uint64_t *pd_virt = phys_to_virt_ptr(pdpt_virt[pdpt_idx] & PTE_ADDR_MASK);

    if (!(pd_virt[pd_idx] & PTE_PRESENT) || (pd_virt[pd_idx] & PTE_PS)) return;
    uint64_t *pt_virt = phys_to_virt_ptr(pd_virt[pd_idx] & PTE_ADDR_MASK);

    pt_virt[pt_idx] = 0;
    invlpg(v);
}

int vmm_get_pte(uint64_t *pml4_virt, uint64_t virt_addr, uint64_t *out_pte) {
    if (!pml4_virt || g_hhdm_offset == 0) {
        return 0;
    }
    uint64_t v = virt_addr & ~(PAGE_SIZE - 1ULL);
    size_t pml4_idx = (v >> 39) & 0x1FFU;
    size_t pdpt_idx = (v >> 30) & 0x1FFU;
    size_t pd_idx   = (v >> 21) & 0x1FFU;
    size_t pt_idx   = (v >> 12) & 0x1FFU;

    if (!(pml4_virt[pml4_idx] & PTE_PRESENT)) return 0;
    uint64_t *pdpt = phys_to_virt_ptr(pml4_virt[pml4_idx] & PTE_ADDR_MASK);
    if (!(pdpt[pdpt_idx] & PTE_PRESENT)) return 0;
    if (pdpt[pdpt_idx] & PTE_PS) {
        if (out_pte) *out_pte = pdpt[pdpt_idx];
        return 1;
    }
    uint64_t *pd = phys_to_virt_ptr(pdpt[pdpt_idx] & PTE_ADDR_MASK);
    if (!(pd[pd_idx] & PTE_PRESENT)) return 0;
    if (pd[pd_idx] & PTE_PS) {
        if (out_pte) *out_pte = pd[pd_idx];
        return 1;
    }
    uint64_t *pt = phys_to_virt_ptr(pd[pd_idx] & PTE_ADDR_MASK);
    if (!(pt[pt_idx] & PTE_PRESENT)) return 0;
    if (out_pte) *out_pte = pt[pt_idx];
    return 1;
}

uint64_t vmm_virt_to_phys(uint64_t *pml4_virt, uint64_t virt_addr) {
    uint64_t pte = 0;
    if (!vmm_get_pte(pml4_virt, virt_addr, &pte)) {
        return 0;
    }
    return (pte & PTE_ADDR_MASK) | (virt_addr & (PAGE_SIZE - 1ULL));
}

int vmm_is_user_range_mapped(uint64_t *pml4_virt, uint64_t virt_addr, size_t len, int need_write) {
    if (!pml4_virt || virt_addr == 0 || virt_addr >= 0x0000800000000000ULL) {
        return 0;
    }
    if (len == 0) {
        len = 1;
    }
    if (virt_addr > 0x0000800000000000ULL - (uint64_t)len) {
        return 0;
    }
    uint64_t start = virt_addr & ~(PAGE_SIZE - 1ULL);
    uint64_t end = (virt_addr + (uint64_t)len + PAGE_SIZE - 1ULL) & ~(PAGE_SIZE - 1ULL);
    for (uint64_t addr = start; addr < end; addr += PAGE_SIZE) {
        uint64_t pte = 0;
        if (!vmm_get_pte(pml4_virt, addr, &pte)) {
            return 0;
        }
        if (!(pte & PTE_USER)) {
            return 0;
        }
        if (need_write && !(pte & PTE_RW)) {
            return 0;
        }
    }
    return 1;
}

void vmm_init(const struct boot_info *bi) {
    if (!bi || bi->magic != BOOT_INFO_MAGIC || bi->hhdm_offset == 0) {
        kprintf("[ERR] VMM: invalid boot_info\n");
        return;
    }

    g_hhdm_offset = bi->hhdm_offset;

    kernel_pml4_phys = pmm_alloc_zero_page();
    if (kernel_pml4_phys == 0) {
        kprintf("[ERR] VMM: failed to alloc PML4\n");
        return;
    }

    kernel_pml4_virt = phys_to_virt_ptr(kernel_pml4_phys);

    uint64_t max_hhdm = 0x20000000ULL;
    for (uint32_t i = 0; i < bi->mmap_count; i++) {
        const struct boot_mmap_entry *e = &bi->mmap[i];
        if (e->type == BOOT_MMAP_USABLE) {
            uint64_t top = e->base + e->length;
            if (top > max_hhdm) {
                max_hhdm = top;
            }
        }
    }
    if (max_hhdm > 0x40000000ULL) {
        max_hhdm = 0x40000000ULL;
    }

    uint64_t hhdm_pdpt_phys = pmm_alloc_zero_page();
    uint64_t hhdm_pd_phys = pmm_alloc_zero_page();
    if (!hhdm_pdpt_phys || !hhdm_pd_phys) {
        kprintf("[ERR] VMM: failed HHDM table alloc\n");
        return;
    }
    uint64_t *hhdm_pdpt = phys_to_virt_ptr(hhdm_pdpt_phys);
    uint64_t *hhdm_pd = phys_to_virt_ptr(hhdm_pd_phys);
    for (uint64_t idx = 0; idx < 512ULL; idx++) {
        uint64_t phys = idx << 21;
        if (phys < max_hhdm) {
            hhdm_pd[idx] = phys | PTE_PRESENT | PTE_RW | PTE_PS | PTE_NO_EXEC;
        }
    }
    hhdm_pdpt[0] = hhdm_pd_phys | PTE_PRESENT | PTE_RW;
    kernel_pml4_virt[256] = hhdm_pdpt_phys | PTE_PRESENT | PTE_RW;

    uint64_t k_phys = bi->kernel_phys_base & ~(PAGE_SIZE - 1ULL);
    uint64_t k_virt = bi->kernel_virt_base & ~(PAGE_SIZE - 1ULL);
    uint64_t k_span = bi->kernel_size;
    if (k_span < 8ULL * 1024ULL * 1024ULL) {
        k_span = 8ULL * 1024ULL * 1024ULL;
    }
    for (uint64_t off = 0; off < k_span; off += PAGE_SIZE) {
        if (vmm_map_page(kernel_pml4_virt, k_virt + off, k_phys + off, PTE_RW) != 0) {
            kprintf("[ERR] VMM: failed kernel map at virt=%p\n", (void *)(uintptr_t)(k_virt + off));
            return;
        }
    }

    get_or_alloc_table(kernel_pml4_virt, 511, PTE_PRESENT | PTE_RW);

    __asm__ volatile ("mov %0, %%cr3" : : "r"(kernel_pml4_phys) : "memory");
    kprintf("[OK] VMM initialized: PML4=%p\n", (void *)(uintptr_t)kernel_pml4_phys);
}

uint64_t *vmm_get_kernel_pml4(void) {
    return kernel_pml4_virt;
}

uint64_t vmm_get_kernel_pml4_phys(void) {
    return kernel_pml4_phys;
}

uint64_t vmm_get_hhdm(void) {
    return g_hhdm_offset;
}

uint64_t *vmm_create_user_pml4(uint64_t *out_phys) {
    uint64_t phys = pmm_alloc_zero_page();
    if (phys == 0) {
        return NULL;
    }
    uint64_t *pml4 = phys_to_virt_ptr(phys);
    for (size_t i = 256; i < 512; i++) {
        pml4[i] = kernel_pml4_virt[i];
    }
    if (out_phys) {
        *out_phys = phys;
    }
    return pml4;
}

uint64_t *vmm_clone_user_pml4(uint64_t *src_pml4, uint64_t *out_phys) {
    uint64_t dst_phys = 0;
    uint64_t *dst_pml4 = vmm_create_user_pml4(&dst_phys);
    if (!dst_pml4) {
        return NULL;
    }

    for (size_t i4 = 0; i4 < 256; i4++) {
        uint64_t e4 = src_pml4[i4];
        if (!(e4 & PTE_PRESENT) || (e4 & PTE_PS)) {
            continue;
        }
        uint64_t *src_pdpt = phys_to_virt_ptr(e4 & PTE_ADDR_MASK);
        for (size_t i3 = 0; i3 < 512; i3++) {
            uint64_t e3 = src_pdpt[i3];
            if (!(e3 & PTE_PRESENT) || (e3 & PTE_PS)) {
                continue;
            }
            uint64_t *src_pd = phys_to_virt_ptr(e3 & PTE_ADDR_MASK);
            for (size_t i2 = 0; i2 < 512; i2++) {
                uint64_t e2 = src_pd[i2];
                if (!(e2 & PTE_PRESENT) || (e2 & PTE_PS)) {
                    continue;
                }
                uint64_t *src_pt = phys_to_virt_ptr(e2 & PTE_ADDR_MASK);
                for (size_t i1 = 0; i1 < 512; i1++) {
                    uint64_t e1 = src_pt[i1];
                    if (!(e1 & PTE_PRESENT) || !(e1 & PTE_USER)) {
                        continue;
                    }
                    uint64_t new_page = pmm_alloc_page();
                    if (new_page == 0) {
                        vmm_destroy_user_pml4(dst_pml4, dst_phys);
                        return NULL;
                    }
                    void *src_data = phys_to_virt_ptr(e1 & PTE_ADDR_MASK);
                    void *dst_data = phys_to_virt_ptr(new_page);
                    memcpy(dst_data, src_data, PAGE_SIZE);
                    uint64_t vaddr = ((uint64_t)i4 << 39) | ((uint64_t)i3 << 30) | ((uint64_t)i2 << 21) | ((uint64_t)i1 << 12);
                    uint64_t flags = e1 & ~PTE_ADDR_MASK;
                    if (vmm_map_page(dst_pml4, vaddr, new_page, flags) != 0) {
                        pmm_free_page(new_page);
                        vmm_destroy_user_pml4(dst_pml4, dst_phys);
                        return NULL;
                    }
                }
            }
        }
    }

    if (out_phys) {
        *out_phys = dst_phys;
    }
    return dst_pml4;
}

void vmm_destroy_user_pml4(uint64_t *pml4_virt, uint64_t pml4_phys) {
    if (!pml4_virt || pml4_phys == 0 || pml4_phys == kernel_pml4_phys) {
        return;
    }

    for (size_t i4 = 0; i4 < 256; i4++) {
        uint64_t e4 = pml4_virt[i4];
        if (!(e4 & PTE_PRESENT)) {
            continue;
        }
        uint64_t pdpt_phys = e4 & PTE_ADDR_MASK;
        uint64_t *pdpt = phys_to_virt_ptr(pdpt_phys);
        for (size_t i3 = 0; i3 < 512; i3++) {
            uint64_t e3 = pdpt[i3];
            if (!(e3 & PTE_PRESENT) || (e3 & PTE_PS)) {
                continue;
            }
            uint64_t pd_phys = e3 & PTE_ADDR_MASK;
            uint64_t *pd = phys_to_virt_ptr(pd_phys);
            for (size_t i2 = 0; i2 < 512; i2++) {
                uint64_t e2 = pd[i2];
                if (!(e2 & PTE_PRESENT) || (e2 & PTE_PS)) {
                    continue;
                }
                uint64_t pt_phys = e2 & PTE_ADDR_MASK;
                uint64_t *pt = phys_to_virt_ptr(pt_phys);
                for (size_t i1 = 0; i1 < 512; i1++) {
                    uint64_t e1 = pt[i1];
                    if ((e1 & PTE_PRESENT) && (e1 & PTE_USER)) {
                        pmm_free_page(e1 & PTE_ADDR_MASK);
                    }
                }
                pmm_free_page(pt_phys);
            }
            pmm_free_page(pd_phys);
        }
        pmm_free_page(pdpt_phys);
    }

    pmm_free_page(pml4_phys);
}

void vmm_switch_pml4(uint64_t pml4_phys) {
    if (pml4_phys != 0) {
        __asm__ volatile ("mov %0, %%cr3" : : "r"(pml4_phys) : "memory");
    }
}
