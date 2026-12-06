#include <stdint.h>
#include "tss.h"
#include "gdt.h"
#include "abi_x86_64.h"
#include "serial.h"
#include "string.h"

#define MSR_GS_BASE        0xC0000101U
#define MSR_KERNEL_GS_BASE 0xC0000102U

static struct tss64 k_tss __attribute__((aligned(16)));
static struct cpu_local k_cpu_local __attribute__((aligned(16)));

void tss_init(uint64_t kernel_rsp0) {
    memset(&k_tss, 0, sizeof(k_tss));
    k_tss.rsp0 = kernel_rsp0;
    k_tss.iopb_offset = (uint16_t)sizeof(struct tss64);
    gdt_set_tss((uint16_t)GDT_TSS_SEL, (uint64_t)(uintptr_t)&k_tss, (uint32_t)(sizeof(struct tss64) - 1U));
    __asm__ volatile ("ltr %%ax" : : "a"((uint16_t)GDT_TSS_SEL));

    k_cpu_local.kstack_top = kernel_rsp0;
    k_cpu_local.user_rsp_scratch = 0;
    abi_wrmsr(MSR_GS_BASE, (uint64_t)(uintptr_t)&k_cpu_local);
    abi_wrmsr(MSR_KERNEL_GS_BASE, 0ULL);

    kprintf("[OK] TSS initialized: rsp0=%p\n", (void *)kernel_rsp0);
}

void tss_set_rsp0(uint64_t rsp0) {
    k_tss.rsp0 = rsp0;
    k_cpu_local.kstack_top = rsp0;
}

uint64_t tss_get_rsp0(void) {
    return k_tss.rsp0;
}
