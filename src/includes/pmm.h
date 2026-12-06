#ifndef BALIZENUX_PMM_H
#define BALIZENUX_PMM_H

#include <stddef.h>
#include <stdint.h>
#include "limine.h"

#define PAGE_SIZE 4096ULL

void pmm_init(struct limine_memmap_response *memmap, uint64_t hhdm_offset);
uint64_t pmm_alloc_page(void);
void pmm_free_page(uint64_t phys_addr);
uint64_t pmm_get_free_pages(void);
uint64_t pmm_get_total_pages(void);

#endif
