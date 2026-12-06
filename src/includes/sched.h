#ifndef BALIZENUX_SCHED_H
#define BALIZENUX_SCHED_H

#include <stdint.h>
#include <stddef.h>

#define MAX_THREADS 16U

enum thread_state {
    THREAD_UNUSED = 0,
    THREAD_READY,
    THREAD_RUNNING,
    THREAD_BLOCKED
};

struct thread_context {
    uint64_t r15;
    uint64_t r14;
    uint64_t r13;
    uint64_t r12;
    uint64_t rbx;
    uint64_t rbp;
    uint64_t rip;
};

struct thread {
    uint32_t id;
    enum thread_state state;
    uint64_t rsp;
    uint64_t stack_base;
    size_t stack_pages;
    uint32_t uid;
    uint32_t gid;
    uint32_t caps;
};

void sched_init(void);
int thread_create(void (*entry)(void), size_t stack_pages, uint32_t uid, uint32_t gid, uint32_t caps);
void sched_yield(void);
void sched_tick(void);
struct thread *sched_current(void);

#endif
