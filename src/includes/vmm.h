#ifndef BALIZENUX_VMM_H
#define BALIZENUX_VMM_H

#include <stdint.h>
#include "limine.h"

#define PTE_PRESENT  (1ULL << 0)
#define PTE_RW       (1ULL << 1)
#define PTE_USER     (1ULL << 2)
#define PTE_PWT      (1ULL << 3)
#define PTE_PCD      (1ULL << 4)
#define PTE_ACCESSED (1ULL << 5)
#define PTE_DIRTY    (1ULL << 6)
#define PTE_PS       (1ULL << 7)
#define PTE_NO_EXEC  (1ULL << 63)

#define PTE_ADDR_MASK 0x000FFFFFFFFFF000ULL

void vmm_init(struct limine_memmap_response *memmap,
              uint64_t hhdm_offset,
              uint64_t kernel_phys_base,
              uint64_t kernel_virt_base);
int vmm_map_page(uint64_t *pml4_virt, uint64_t virt_addr, uint64_t phys_addr, uint64_t flags);
void vmm_unmap_page(uint64_t *pml4_virt, uint64_t virt_addr);
uint64_t *vmm_get_kernel_pml4(void);

#endif
