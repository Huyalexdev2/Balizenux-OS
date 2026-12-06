#include <stdint.h>
#include <stddef.h>
#include "syscall.h"
#include "sched.h"
#include "vfs.h"
#include "serial.h"

#define MSR_EFER        0xC0000080U
#define MSR_STAR        0xC0000081U
#define MSR_LSTAR       0xC0000082U
#define MSR_FMASK       0xC0000084U

#define EFER_SCE        (1ULL << 0)
#define RFLAGS_IF       (1ULL << 9)
#define KERNEL_SPACE_LO 0xFFFF800000000000ULL

extern void syscall_entry(void);

static inline uint64_t rdmsr_u64(uint32_t msr) {
    uint32_t lo = 0;
    uint32_t hi = 0;
    __asm__ volatile ("rdmsr" : "=a"(lo), "=d"(hi) : "c"(msr));
    return ((uint64_t)hi << 32) | lo;
}

static inline void wrmsr_u64(uint32_t msr, uint64_t val) {
    uint32_t lo = (uint32_t)(val & 0xFFFFFFFFU);
    uint32_t hi = (uint32_t)(val >> 32);
    __asm__ volatile ("wrmsr" : : "c"(msr), "a"(lo), "d"(hi));
}

static int ptr_valid_for_syscall(const void *ptr) {
    if (!ptr) {
        return 0;
    }
    uint64_t addr = (uint64_t)(uintptr_t)ptr;
    struct thread *cur = sched_current();
    if (cur && cur->uid != 0U && addr >= KERNEL_SPACE_LO) {
        return 0;
    }
    return 1;
}

void syscall_init(void) {
    uint64_t efer = rdmsr_u64(MSR_EFER);
    efer |= EFER_SCE;
    wrmsr_u64(MSR_EFER, efer);

    uint64_t star = ((uint64_t)0x08U << 32) | ((uint64_t)0x18U << 48);
    wrmsr_u64(MSR_STAR, star);
    wrmsr_u64(MSR_LSTAR, (uint64_t)(uintptr_t)syscall_entry);
    wrmsr_u64(MSR_FMASK, RFLAGS_IF);

    kprintf("[OK] Syscall MSRs initialized\n");
}

uint64_t syscall_dispatch(struct syscall_regs *regs) {
    if (!regs) {
        return (uint64_t)-22LL;
    }

    struct thread *cur = sched_current();

    switch ((uint32_t)regs->rax) {
        case SYS_READ: {
            void *buf = (void *)(uintptr_t)regs->rsi;
            size_t len = (size_t)regs->rdx;
            if (!ptr_valid_for_syscall(buf)) {
                return (uint64_t)-14LL;
            }
            return (uint64_t)vfs_read((int)regs->rdi, buf, len);
        }
        case SYS_WRITE: {
            const void *buf = (const void *)(uintptr_t)regs->rsi;
            size_t len = (size_t)regs->rdx;
            if (!ptr_valid_for_syscall(buf)) {
                return (uint64_t)-14LL;
            }
            return (uint64_t)vfs_write((int)regs->rdi, buf, len);
        }
        case SYS_OPEN: {
            const char *path = (const char *)(uintptr_t)regs->rdi;
            if (!ptr_valid_for_syscall(path)) {
                return (uint64_t)-14LL;
            }
            return (uint64_t)vfs_open(path, (uint32_t)regs->rsi);
        }
        case SYS_CLOSE:
            return (uint64_t)vfs_close((int)regs->rdi);
        case SYS_GETPID:
            return cur ? (uint64_t)cur->id : 0ULL;
        case SYS_GETUID:
            return cur ? (uint64_t)cur->uid : 0ULL;
        case SYS_EXIT:
            if (cur) {
                cur->state = THREAD_BLOCKED;
                sched_yield();
            }
            return 0ULL;
        default:
            return (uint64_t)-38LL;
    }
}
