#include <stdint.h>
#include <stddef.h>
#include "kernel.h"
#include "gdt.h"
#include "tss.h"
#include "idt.h"
#include "irq.h"
#include "arch.h"
#include "power.h"
#include "serial.h"
#include "pmm.h"
#include "vmm.h"
#include "heap.h"
#include "sched.h"
#include "syscall.h"
#include "vfs.h"
#include "tty.h"

static uint8_t xsize_boot_kstack[16384] __attribute__((aligned(16)));

void kmain(const struct boot_info *bi) {
    serial_init();
    kprintf("[XMIZE] Kernel initialization started\n");

    if (!bi || bi->magic != BOOT_INFO_MAGIC) {
        kputs("[ERR] Invalid boot_info magic\n");
        cpu_halt_forever();
    }

    sched_init();
    gdt_init();
    idt_init();
    irq_init();
    timer_sleep_ticks(2);
    kprintf("[INFO] Timer ticks: %u\n", (uint32_t)timer_get_ticks());

    syscall_init();
    tss_init((uint64_t)(uintptr_t)(xsize_boot_kstack + sizeof(xsize_boot_kstack)));

    pmm_init(bi);
    vmm_init(bi);

    heap_init(0xFFFFFFFF90000000ULL, 64);
    tty_init();
    vfs_init();

    power_init((void *)(uintptr_t)bi->rsdp_phys, bi->hhdm_offset);

    kprintf("[OK] Xmize kernel ready (kmain=%p)\n", (void *)kmain);
}
