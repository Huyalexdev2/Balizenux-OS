#ifndef BALIZENUX_TSS_H
#define BALIZENUX_TSS_H

#include <stdint.h>

struct __attribute__((packed)) tss64 {
    uint32_t reserved0;
    uint64_t rsp0;
    uint64_t rsp1;
    uint64_t rsp2;
    uint64_t reserved1;
    uint64_t ist1;
    uint64_t ist2;
    uint64_t ist3;
    uint64_t ist4;
    uint64_t ist5;
    uint64_t ist6;
    uint64_t ist7;
    uint64_t reserved2;
    uint16_t reserved3;
    uint16_t iopb_offset;
};

struct cpu_local {
    uint64_t kstack_top;
    uint64_t user_rsp_scratch;
} __attribute__((packed));

void tss_init(uint64_t kernel_rsp0);
void tss_set_rsp0(uint64_t rsp0);
uint64_t tss_get_rsp0(void);
void enter_ring3(uint64_t entry, uint64_t user_stack) __attribute__((noreturn));

#endif
