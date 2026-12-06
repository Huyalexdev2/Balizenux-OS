#include <stdint.h>
#include <stddef.h>
#include <stdarg.h>
#include <limine.h>

#include "gdt.h"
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

__attribute__((used, section(".limine_requests")))
static volatile LIMINE_BASE_REVISION(3)

__attribute__((used, section(".limine_requests")))
static volatile struct limine_hhdm_request hhdm_request = {
    .id = LIMINE_HHDM_REQUEST,
    .revision = 0
};

__attribute__((used, section(".limine_requests")))
static volatile struct limine_rsdp_request rsdp_request = {
    .id = LIMINE_RSDP_REQUEST,
    .revision = 0
};

__attribute__((used, section(".limine_requests")))
static volatile struct limine_memmap_request memmap_request = {
    .id = LIMINE_MEMMAP_REQUEST,
    .revision = 0
};

__attribute__((used, section(".limine_requests")))
static volatile struct limine_kernel_address_request kernel_addr_request = {
    .id = LIMINE_KERNEL_ADDRESS_REQUEST,
    .revision = 0
};

#define COM1_PORT 0x3F8

void kmain(void) {
    serial_init();
    sched_init();
    gdt_init();
    idt_init();
    irq_init();
    timer_sleep_ticks(10);
    kprintf("[INFO] Timer ticks after wait: %u\n", (uint32_t)timer_get_ticks());

    syscall_init();
    

    if (LIMINE_BASE_REVISION_SUPPORTED == 0) {
        kputs("[ERR] Limine base revision not supported\n");
        cpu_halt_forever();
    } 

    uint64_t hhdm_offset = 0;
    if (hhdm_request.response != NULL) {
        hhdm_offset = hhdm_request.response->offset;
    }

    pmm_init(memmap_request.response, hhdm_offset);
    uint64_t p1 = pmm_alloc_page();
    uint64_t p2 = pmm_alloc_page();
    kprintf("[INFO] Allocated pages: p1=%p, p2=%p\n",
            (void *)(uintptr_t)p1, (void *)(uintptr_t)p2);
    pmm_free_page(p1);
    pmm_free_page(p2);

    void *rsdp_addr = NULL;
    if (rsdp_request.response != NULL) {
        rsdp_addr = rsdp_request.response->address;
    }

    uint64_t k_phys_base = 0;
    if (kernel_addr_request.response != NULL) {
        k_phys_base = kernel_addr_request.response->physical_base;
    }

    vmm_init(memmap_request.response, hhdm_offset, k_phys_base, (uint64_t)(uintptr_t)kmain);

    heap_init(0xffffffff90000000ULL, 16);
    void *h1 = kmalloc(64);
    void *h2 = kmalloc(256);
    kprintf("[INFO] Heap alloc: h1=%p, h2=%p\n", h1, h2);
    kfree(h1);
    kfree(h2);

    vfs_mkdir("/etc", 0, 0, 0755);
    vfs_create_file("/etc/motd", 0, 0, 0644);
    int fd = vfs_open("/etc/motd", VFS_O_WRONLY);
    if (fd >= 0) {
        vfs_write(fd, "Balizenux VFS ready\n", 20);
        vfs_close(fd);
    }
    vfs_list_nodes();

    power_init(rsdp_addr, hhdm_offset);

    kprintf("[OK] Balizenux booted! kmain=%p\n", (void *)kmain);
    kprintf("[INFO] Kernel=Balizenux, Arch=x86_64, RSDP=%p\n", rsdp_addr);
    kprintf("[INFO] Shutting down via ACPI/VM...\n");

    power_shutdown();
}
