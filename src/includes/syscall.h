#ifndef BALIZENUX_SYSCALL_H
#define BALIZENUX_SYSCALL_H

#include <stdint.h>
#include <stddef.h>

#define SYS_READ    0U
#define SYS_WRITE   1U
#define SYS_OPEN    2U
#define SYS_CLOSE   3U
#define SYS_GETPID  39U
#define SYS_GETUID  102U
#define SYS_EXIT    60U

struct syscall_regs {
    uint64_t r15;
    uint64_t r14;
    uint64_t r13;
    uint64_t r12;
    uint64_t rbp;
    uint64_t rbx;
    uint64_t r11;
    uint64_t rcx;
    uint64_t rdx;
    uint64_t rsi;
    uint64_t rdi;
    uint64_t rax;
};

void syscall_init(void);
uint64_t syscall_dispatch(struct syscall_regs *regs);

#endif
