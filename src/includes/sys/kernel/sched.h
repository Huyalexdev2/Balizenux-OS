#ifndef BALIZENUX_SCHED_H
#define BALIZENUX_SCHED_H

#include <stdint.h>
#include <stddef.h>
#include "vfs.h"

#define MAX_PROCS 64U
#define KSTACK_PAGES 4U

enum proc_state {
    PROC_UNUSED = 0,
    PROC_READY,
    PROC_RUNNING,
    PROC_BLOCKED,
    PROC_ZOMBIE
};

struct syscall_regs;

struct process {
    uint32_t pid;
    uint32_t ppid;
    enum proc_state state;
    uint64_t rsp;
    uint64_t kstack_base;
    uint64_t kstack_top;
    uint64_t *pml4_virt;
    uint64_t pml4_phys;
    uint64_t brk_start;
    uint64_t brk_curr;
    uint64_t mmap_curr;
    uint32_t uid;
    uint32_t gid;
    uint32_t caps;
    int32_t  exit_status;
    uint32_t pending_sig;
    char     cwd[VFS_MAX_PATH];
    char     name[64];
    struct vfs_file *fd_table[VFS_MAX_FDS];
};

struct proc_info {
    uint32_t pid;
    uint32_t ppid;
    uint32_t uid;
    uint32_t state;
    char name[64];
};

void sched_init(void);
void sched_yield(void);
void sched_tick(void);
struct process *proc_current(void);

int proc_spawn_init(const char *path, char *const argv[], char *const envp[]);
int64_t proc_fork(struct syscall_regs *parent_regs);
int64_t proc_execve(struct syscall_regs *regs, const char *path, char *const argv[], char *const envp[]);
int64_t proc_waitpid(int32_t pid, int32_t *status_out, int options);
void proc_exit(int status) __attribute__((noreturn));
int proc_kill(int32_t pid, int sig);
uint64_t proc_brk(uint64_t addr);
uint64_t proc_mmap(uint64_t addr, size_t len, uint64_t prot, uint64_t flags);
int proc_munmap(uint64_t addr, size_t len);
int proc_chdir(const char *path);
int proc_getcwd(char *buf, size_t size);
int proc_getprocs(struct proc_info *out, size_t max_count);

#endif
