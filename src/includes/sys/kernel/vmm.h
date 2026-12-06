#ifndef BALIZENUX_VMM_H
#define BALIZENUX_VMM_H

#include <stdint.h>
#include <stddef.h>
#include "boot_info.h"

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

void vmm_init(const struct boot_info *bi);
int vmm_map_page(uint64_t *pml4_virt, uint64_t virt_addr, uint64_t phys_addr, uint64_t flags);
void vmm_unmap_page(uint64_t *pml4_virt, uint64_t virt_addr);
uint64_t *vmm_get_kernel_pml4(void);
uint64_t vmm_get_kernel_pml4_phys(void);
uint64_t vmm_get_hhdm(void);
uint64_t vmm_virt_to_phys(uint64_t *pml4_virt, uint64_t virt_addr);
int vmm_get_pte(uint64_t *pml4_virt, uint64_t virt_addr, uint64_t *out_pte);
int vmm_is_user_range_mapped(uint64_t *pml4_virt, uint64_t virt_addr, size_t len, int need_write);
uint64_t *vmm_create_user_pml4(uint64_t *out_phys);
uint64_t *vmm_clone_user_pml4(uint64_t *src_pml4, uint64_t *out_phys);
void vmm_destroy_user_pml4(uint64_t *pml4_virt, uint64_t pml4_phys);
void vmm_switch_pml4(uint64_t pml4_phys);

#endif
