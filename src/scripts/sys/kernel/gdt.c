#include <stdint.h>
#include "gdt.h"
#include "serial.h"

struct gdt_entry {
    uint16_t limit_low;
    uint16_t base_low;
    uint8_t  base_mid;
    uint8_t  access;
    uint8_t  granularity;
    uint8_t  base_high;
} __attribute__((packed));

struct gdt_tss_desc {
    uint16_t limit_low;
    uint16_t base_low;
    uint8_t  base_mid;
    uint8_t  access;
    uint8_t  granularity;
    uint8_t  base_high;
    uint32_t base_upper;
    uint32_t reserved;
} __attribute__((packed));

struct gdt_ptr {
    uint16_t limit;
    uint64_t base;
} __attribute__((packed));

static struct gdt_entry gdt[7] __attribute__((aligned(16)));
static struct gdt_ptr gdtr;

extern void gdt_flush(uint64_t gdtr_addr, uint16_t code_sel, uint16_t data_sel);

static void gdt_set_gate(int idx, uint32_t base, uint32_t limit, uint8_t access, uint8_t gran) {
    gdt[idx].base_low    = (uint16_t)(base & 0xFFFFU);
    gdt[idx].base_mid    = (uint8_t)((base >> 16) & 0xFFU);
    gdt[idx].base_high   = (uint8_t)((base >> 24) & 0xFFU);
    gdt[idx].limit_low   = (uint16_t)(limit & 0xFFFFU);
    gdt[idx].granularity = (uint8_t)(((limit >> 16) & 0x0FU) | (gran & 0xF0U));
    gdt[idx].access      = access;
}

void gdt_set_tss(uint16_t selector, uint64_t base, uint32_t limit) {
    int idx = (int)(selector >> 3);
    struct gdt_tss_desc *desc = (struct gdt_tss_desc *)&gdt[idx];
    desc->limit_low   = (uint16_t)(limit & 0xFFFFU);
    desc->base_low    = (uint16_t)(base & 0xFFFFU);
    desc->base_mid    = (uint8_t)((base >> 16) & 0xFFU);
    desc->access      = 0x89U;
    desc->granularity = (uint8_t)((limit >> 16) & 0x0FU);
    desc->base_high   = (uint8_t)((base >> 24) & 0xFFU);
    desc->base_upper  = (uint32_t)((base >> 32) & 0xFFFFFFFFU);
    desc->reserved    = 0U;
}

void gdt_init(void) {
    gdt_set_gate(0, 0, 0, 0x00, 0x00);
    gdt_set_gate(1, 0, 0, 0x9A, 0x20);
    gdt_set_gate(2, 0, 0, 0x92, 0x00);
    gdt_set_gate(3, 0, 0, 0xF2, 0x00);
    gdt_set_gate(4, 0, 0, 0xFA, 0x20);

    gdtr.limit = (uint16_t)(sizeof(gdt) - 1U);
    gdtr.base  = (uint64_t)(uintptr_t)&gdt[0];

    gdt_flush((uint64_t)(uintptr_t)&gdtr, GDT_KERNEL_CODE, GDT_KERNEL_DATA);
    kprintf("[OK] GDT initialized\n");
}
