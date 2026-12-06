#include <stdint.h>
#include <stddef.h>
#include "sched.h"
#include "pmm.h"
#include "vmm.h"
#include "serial.h"

#define THREAD_STACK_VIRT_BASE 0xffffffffa0000000ULL
#define THREAD_STACK_STRIDE    0x0000000000010000ULL

extern void context_switch(uint64_t *old_rsp, uint64_t new_rsp);

static struct thread threads[MAX_THREADS];
static int current_idx = -1;
static uint32_t next_tid = 1;

static void thread_trampoline(void) {
    __asm__ volatile ("sti");
    for (;;) {
        __asm__ volatile ("hlt");
    }
}

void sched_init(void) {
    for (size_t i = 0; i < MAX_THREADS; i++) {
        threads[i].state = THREAD_UNUSED;
    }

    threads[0].id = next_tid++;
    threads[0].state = THREAD_RUNNING;
    threads[0].rsp = 0;
    threads[0].stack_base = 0;
    threads[0].stack_pages = 0;
    threads[0].uid = 0;
    threads[0].gid = 0;
    threads[0].caps = 0xFFFFFFFFU;
    current_idx = 0;

    kprintf("[OK] Scheduler initialized (main tid=%u)\n", threads[0].id);
}

int thread_create(void (*entry)(void), size_t stack_pages, uint32_t uid, uint32_t gid, uint32_t caps) {
    if (!entry) {
        return -1;
    }
    if (stack_pages == 0) {
        stack_pages = 2;
    }

    int slot = -1;
    for (size_t i = 1; i < MAX_THREADS; i++) {
        if (threads[i].state == THREAD_UNUSED) {
            slot = (int)i;
            break;
        }
    }
    if (slot < 0) {
        return -1;
    }

    uint64_t *pml4 = vmm_get_kernel_pml4();
    if (!pml4) {
        return -1;
    }

    uint64_t base_virt = THREAD_STACK_VIRT_BASE + ((uint64_t)slot * THREAD_STACK_STRIDE);
    for (size_t p = 0; p < stack_pages; p++) {
        uint64_t phys = pmm_alloc_page();
        if (phys == 0) {
            return -1;
        }
        uint64_t vaddr = base_virt + (p * PAGE_SIZE);
        if (vmm_map_page(pml4, vaddr, phys, PTE_RW | PTE_NO_EXEC) != 0) {
            pmm_free_page(phys);
            return -1;
        }
    }

    uint64_t sp = base_virt + (stack_pages * PAGE_SIZE);
    sp &= ~0xFULL;

    sp -= sizeof(uint64_t);
    *(uint64_t *)(uintptr_t)sp = (uint64_t)(uintptr_t)thread_trampoline;

    sp -= sizeof(uint64_t);
    *(uint64_t *)(uintptr_t)sp = (uint64_t)(uintptr_t)entry;

    sp -= sizeof(uint64_t);
    *(uint64_t *)(uintptr_t)sp = 0;

    sp -= sizeof(uint64_t);
    *(uint64_t *)(uintptr_t)sp = 0;

    sp -= sizeof(uint64_t);
    *(uint64_t *)(uintptr_t)sp = 0;

    sp -= sizeof(uint64_t);
    *(uint64_t *)(uintptr_t)sp = 0;

    sp -= sizeof(uint64_t);
    *(uint64_t *)(uintptr_t)sp = 0;

    sp -= sizeof(uint64_t);
    *(uint64_t *)(uintptr_t)sp = 0;

    threads[slot].id = next_tid++;
    threads[slot].state = THREAD_READY;
    threads[slot].rsp = sp;
    threads[slot].stack_base = base_virt;
    threads[slot].stack_pages = stack_pages;
    threads[slot].uid = uid;
    threads[slot].gid = gid;
    threads[slot].caps = caps;

    kprintf("[OK] Thread created: tid=%u uid=%u gid=%u\n", threads[slot].id, uid, gid);
    return (int)threads[slot].id;
}

static int pick_next_thread(int from_idx) {
    for (size_t offset = 1; offset <= MAX_THREADS; offset++) {
        int idx = (from_idx + (int)offset) % (int)MAX_THREADS;
        if (threads[idx].state == THREAD_READY) {
            return idx;
        }
    }
    return from_idx;
}

void sched_yield(void) {
    if (current_idx < 0) {
        return;
    }

    int prev = current_idx;
    int next = pick_next_thread(prev);
    if (next == prev) {
        return;
    }

    if (threads[prev].state == THREAD_RUNNING) {
        threads[prev].state = THREAD_READY;
    }
    threads[next].state = THREAD_RUNNING;
    current_idx = next;

    context_switch(&threads[prev].rsp, threads[next].rsp);
}

void sched_tick(void) {
    if (current_idx < 0) {
        return;
    }
    int next = pick_next_thread(current_idx);
    if (next != current_idx) {
        sched_yield();
    }
}

struct thread *sched_current(void) {
    if (current_idx < 0) {
        return NULL;
    }
    return &threads[current_idx];
}
