#ifndef BALIZENUX_HEAP_H
#define BALIZENUX_HEAP_H

#include <stddef.h>
#include <stdint.h>

void heap_init(uint64_t heap_start_virt, size_t initial_pages);
void *kmalloc(size_t size);
void kfree(void *ptr);

#endif
