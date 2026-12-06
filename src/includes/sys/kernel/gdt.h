#ifndef BALIZENUX_GDT_H
#define BALIZENUX_GDT_H

#include <stdint.h>

#define GDT_KERNEL_CODE 0x08U
#define GDT_KERNEL_DATA 0x10U
#define GDT_USER_DATA   0x18U
#define GDT_USER_CODE   0x20U
#define GDT_TSS_SEL     0x28U

#define USER_DS_SEL     (GDT_USER_DATA | 3U)
#define USER_CS_SEL     (GDT_USER_CODE | 3U)

void gdt_init(void);
void gdt_set_tss(uint16_t selector, uint64_t base, uint32_t limit);

#endif
