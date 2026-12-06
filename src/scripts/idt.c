#include <stdint.h>
#include "idt.h"
#include "gdt.h"
#include "irq.h"
#include "serial.h"

struct idt_entry {
    uint16_t offset_low;
    uint16_t selector;
    uint8_t  ist;
    uint8_t  type_attr;
    uint16_t offset_mid;
    uint32_t offset_high;
    uint32_t zero;
} __attribute__((packed));

struct idt_ptr {
    uint16_t limit;
    uint64_t base;
} __attribute__((packed));

static struct idt_entry idt[256] __attribute__((aligned(16)));
static struct idt_ptr idtr;

extern void isr_stub_0(void);
extern void isr_stub_6(void);
extern void isr_stub_8(void);
extern void isr_stub_13(void);
extern void isr_stub_14(void);
extern void isr_stub_32(void);
extern void isr_stub_33(void);

static void idt_set_gate(uint8_t vec, void (*isr)(void), uint8_t type_attr) {
    uint64_t addr = (uint64_t)(uintptr_t)isr;
    idt[vec].offset_low  = addr & 0xFFFF;
    idt[vec].selector    = GDT_KERNEL_CODE;
    idt[vec].ist         = 0;
    idt[vec].type_attr   = type_attr;
    idt[vec].offset_mid  = (addr >> 16) & 0xFFFF;
    idt[vec].offset_high = (addr >> 32) & 0xFFFFFFFF;
    idt[vec].zero        = 0;
}

void idt_init(void) {
    idt_set_gate(0,  isr_stub_0,  0x8E);
    idt_set_gate(6,  isr_stub_6,  0x8E);
    idt_set_gate(8,  isr_stub_8,  0x8E);
    idt_set_gate(13, isr_stub_13, 0x8E);
    idt_set_gate(14, isr_stub_14, 0x8E);
    idt_set_gate(32, isr_stub_32, 0x8E);
    idt_set_gate(33, isr_stub_33, 0x8E);

    idtr.limit = sizeof(idt) - 1;
    idtr.base  = (uint64_t)(uintptr_t)&idt[0];

    __asm__ volatile ("lidt %0" : : "m"(idtr) : "memory");
    kprintf("[OK] IDT initialized\n");
}

void isr_handler(struct interrupt_frame *frame) {
    if (frame->vector >= 32) {
        irq_handler(frame);
        return;
    }

    uint64_t cr2 = 0;
    if (frame->vector == 14) {
        __asm__ volatile ("mov %%cr2, %0" : "=r"(cr2));
    }

    kprintf("\n[PANIC] CPU Exception vec=%u err=0x%x rip=%p cr2=%p\n",
            (uint32_t)frame->vector,
            (uint32_t)frame->error_code,
            (void *)(uintptr_t)frame->rip,
            (void *)(uintptr_t)cr2);

    for (;;) {
        __asm__ volatile ("cli; hlt");
    }
}
