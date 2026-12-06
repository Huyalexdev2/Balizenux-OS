#include <stdint.h>
#include <stddef.h>
#include "syscall.h"
#include "sched.h"
#include "vfs.h"
#include "vmm.h"
#include "power.h"
#include "serial.h"
#include "string.h"

#define MSR_EFER        0xC0000080U
#define MSR_STAR        0xC0000081U
#define MSR_LSTAR       0xC0000082U
#define MSR_FMASK       0xC0000084U

#define EFER_SCE        (1ULL << 0)
#define RFLAGS_IF       (1ULL << 9)
#define USER_SPACE_MAX  0x0000800000000000ULL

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

static int validate_user_ptr(const void *ptr, size_t len, int need_write) {
    if (!ptr) {
        return 0;
    }
    uint64_t addr = (uint64_t)(uintptr_t)ptr;
    if (addr >= USER_SPACE_MAX) {
        return 0;
    }
    if (len > 0 && addr > USER_SPACE_MAX - (uint64_t)len) {
        return 0;
    }
    struct process *cur = proc_current();
    if (cur && cur->pml4_virt) {
        return vmm_is_user_range_mapped(cur->pml4_virt, addr, len ? len : 1, need_write);
    }
    return 1;
}

static int validate_user_str(const char *str) {
    if (!validate_user_ptr(str, 1, 0)) {
        return 0;
    }
    struct process *cur = proc_current();
    uint64_t *pml4 = cur ? cur->pml4_virt : NULL;
    for (size_t i = 0; i < 4096; i++) {
        uint64_t addr = (uint64_t)(uintptr_t)(str + i);
        if (addr >= USER_SPACE_MAX) {
            return 0;
        }
        if (pml4 && !vmm_is_user_range_mapped(pml4, addr, 1, 0)) {
            return 0;
        }
        if (str[i] == '\0') {
            return 1;
        }
    }
    return 0;
}

void syscall_init(void) {
    uint64_t efer = rdmsr_u64(MSR_EFER);
    efer |= EFER_SCE;
    wrmsr_u64(MSR_EFER, efer);

    uint64_t star = ((uint64_t)0x08U << 32) | ((uint64_t)0x10U << 48);
    wrmsr_u64(MSR_STAR, star);
    wrmsr_u64(MSR_LSTAR, (uint64_t)(uintptr_t)syscall_entry);
    wrmsr_u64(MSR_FMASK, RFLAGS_IF);

    kprintf("[OK] Syscall MSRs initialized\n");
}

uint64_t syscall_dispatch(struct syscall_regs *regs) {
    if (!regs) {
        return (uint64_t)SYSCALL_ERR_INVAL;
    }

    struct process *cur = proc_current();
    const char *cwd = cur ? cur->cwd : "/";

    switch ((uint32_t)regs->rax) {
        case SYS_READ: {
            void *buf = (void *)(uintptr_t)regs->rsi;
            size_t len = (size_t)regs->rdx;
            if (len > 0 && !validate_user_ptr(buf, len, 1)) {
                return (uint64_t)SYSCALL_ERR_FAULT;
            }
            return (uint64_t)vfs_read((int)regs->rdi, buf, len);
        }
        case SYS_WRITE: {
            const void *buf = (const void *)(uintptr_t)regs->rsi;
            size_t len = (size_t)regs->rdx;
            if (len > 0 && !validate_user_ptr(buf, len, 0)) {
                return (uint64_t)SYSCALL_ERR_FAULT;
            }
            return (uint64_t)vfs_write((int)regs->rdi, buf, len);
        }
        case SYS_OPEN: {
            const char *path = (const char *)(uintptr_t)regs->rdi;
            if (!validate_user_str(path)) {
                return (uint64_t)SYSCALL_ERR_FAULT;
            }
            return (uint64_t)vfs_open_at(cwd, path, (uint32_t)regs->rsi, (uint16_t)regs->rdx);
        }
        case SYS_CLOSE:
            return (uint64_t)vfs_close((int)regs->rdi);
        case SYS_STAT: {
            const char *path = (const char *)(uintptr_t)regs->rdi;
            struct vfs_stat *st = (struct vfs_stat *)(uintptr_t)regs->rsi;
            if (!validate_user_str(path) || !validate_user_ptr(st, sizeof(*st), 1)) {
                return (uint64_t)SYSCALL_ERR_FAULT;
            }
            return (uint64_t)vfs_stat_at(cwd, path, st, 1);
        }
        case SYS_FSTAT: {
            struct vfs_stat *st = (struct vfs_stat *)(uintptr_t)regs->rsi;
            if (!validate_user_ptr(st, sizeof(*st), 1)) {
                return (uint64_t)SYSCALL_ERR_FAULT;
            }
            return (uint64_t)vfs_fstat((int)regs->rdi, st);
        }
        case SYS_LSTAT: {
            const char *path = (const char *)(uintptr_t)regs->rdi;
            struct vfs_stat *st = (struct vfs_stat *)(uintptr_t)regs->rsi;
            if (!validate_user_str(path) || !validate_user_ptr(st, sizeof(*st), 1)) {
                return (uint64_t)SYSCALL_ERR_FAULT;
            }
            return (uint64_t)vfs_stat_at(cwd, path, st, 0);
        }
        case SYS_LSEEK:
            return (uint64_t)vfs_lseek((int)regs->rdi, (int64_t)regs->rsi, (int)regs->rdx);
        case SYS_MMAP:
            return proc_mmap(regs->rdi, (size_t)regs->rsi, regs->rdx, regs->r10);
        case SYS_MUNMAP:
            return (uint64_t)proc_munmap(regs->rdi, (size_t)regs->rsi);
        case SYS_BRK:
            return proc_brk(regs->rdi);
        case SYS_IOCTL: {
            void *arg = (void *)(uintptr_t)regs->rdx;
            if (arg && !validate_user_ptr(arg, 4, 0)) {
                return (uint64_t)SYSCALL_ERR_FAULT;
            }
            return (uint64_t)vfs_ioctl((int)regs->rdi, regs->rsi, arg);
        }
        case SYS_PIPE: {
            int *fds = (int *)(uintptr_t)regs->rdi;
            if (!validate_user_ptr(fds, sizeof(int) * 2U, 1)) {
                return (uint64_t)SYSCALL_ERR_FAULT;
            }
            return (uint64_t)vfs_pipe(fds);
        }
        case SYS_DUP:
            return (uint64_t)vfs_dup((int)regs->rdi);
        case SYS_DUP2:
            return (uint64_t)vfs_dup2((int)regs->rdi, (int)regs->rsi);
        case SYS_GETPID:
            return cur ? (uint64_t)cur->pid : 0ULL;
        case SYS_GETPPID:
            return cur ? (uint64_t)cur->ppid : 0ULL;
        case SYS_FORK:
            return (uint64_t)proc_fork(regs);
        case SYS_EXECVE: {
            const char *path = (const char *)(uintptr_t)regs->rdi;
            char *const *argv = (char *const *)(uintptr_t)regs->rsi;
            char *const *envp = (char *const *)(uintptr_t)regs->rdx;
            if (!validate_user_str(path)) {
                return (uint64_t)SYSCALL_ERR_FAULT;
            }
            if (argv && !validate_user_ptr(argv, sizeof(char *), 0)) {
                return (uint64_t)SYSCALL_ERR_FAULT;
            }
            if (envp && !validate_user_ptr(envp, sizeof(char *), 0)) {
                return (uint64_t)SYSCALL_ERR_FAULT;
            }
            return (uint64_t)proc_execve(regs, path, argv, envp);
        }
        case SYS_EXIT:
            proc_exit((int)regs->rdi);
            return 0ULL;
        case SYS_WAITPID: {
            int32_t *st = (int32_t *)(uintptr_t)regs->rsi;
            if (st && !validate_user_ptr(st, sizeof(int32_t), 1)) {
                return (uint64_t)SYSCALL_ERR_FAULT;
            }
            return (uint64_t)proc_waitpid((int32_t)regs->rdi, st, (int)regs->rdx);
        }
        case SYS_KILL:
            return (uint64_t)proc_kill((int32_t)regs->rdi, (int)regs->rsi);
        case SYS_UNAME: {
            struct utsname_k *u = (struct utsname_k *)(uintptr_t)regs->rdi;
            if (!validate_user_ptr(u, sizeof(*u), 1)) {
                return (uint64_t)SYSCALL_ERR_FAULT;
            }
            memset(u, 0, sizeof(*u));
            strcpy(u->sysname, "Balizenux");
            strcpy(u->nodename, "balizenux");
            strcpy(u->release, "1.0.0-xmize");
            strcpy(u->version, "Xmize x86_64");
            strcpy(u->machine, "x86_64");
            return 0ULL;
        }
        case SYS_GETCWD: {
            char *buf = (char *)(uintptr_t)regs->rdi;
            size_t sz = (size_t)regs->rsi;
            if (!validate_user_ptr(buf, sz, 1)) {
                return (uint64_t)SYSCALL_ERR_FAULT;
            }
            return (uint64_t)proc_getcwd(buf, sz);
        }
        case SYS_CHDIR: {
            const char *path = (const char *)(uintptr_t)regs->rdi;
            if (!validate_user_str(path)) {
                return (uint64_t)SYSCALL_ERR_FAULT;
            }
            return (uint64_t)proc_chdir(path);
        }
        case SYS_RENAME: {
            const char *oldp = (const char *)(uintptr_t)regs->rdi;
            const char *newp = (const char *)(uintptr_t)regs->rsi;
            if (!validate_user_str(oldp) || !validate_user_str(newp)) {
                return (uint64_t)SYSCALL_ERR_FAULT;
            }
            return (uint64_t)vfs_rename_at(cwd, oldp, newp);
        }
        case SYS_MKDIR: {
            const char *path = (const char *)(uintptr_t)regs->rdi;
            if (!validate_user_str(path)) {
                return (uint64_t)SYSCALL_ERR_FAULT;
            }
            uint32_t uid = cur ? cur->uid : 0U;
            uint32_t gid = cur ? cur->gid : 0U;
            return (uint64_t)vfs_mkdir_at(cwd, path, uid, gid, (uint16_t)regs->rsi);
        }
        case SYS_RMDIR: {
            const char *path = (const char *)(uintptr_t)regs->rdi;
            if (!validate_user_str(path)) {
                return (uint64_t)SYSCALL_ERR_FAULT;
            }
            return (uint64_t)vfs_rmdir_at(cwd, path);
        }
        case SYS_LINK: {
            const char *oldp = (const char *)(uintptr_t)regs->rdi;
            const char *newp = (const char *)(uintptr_t)regs->rsi;
            if (!validate_user_str(oldp) || !validate_user_str(newp)) {
                return (uint64_t)SYSCALL_ERR_FAULT;
            }
            return (uint64_t)vfs_link_at(cwd, oldp, newp);
        }
        case SYS_UNLINK: {
            const char *path = (const char *)(uintptr_t)regs->rdi;
            if (!validate_user_str(path)) {
                return (uint64_t)SYSCALL_ERR_FAULT;
            }
            return (uint64_t)vfs_unlink_at(cwd, path);
        }
        case SYS_SYMLINK: {
            const char *target = (const char *)(uintptr_t)regs->rdi;
            const char *linkp = (const char *)(uintptr_t)regs->rsi;
            if (!validate_user_str(target) || !validate_user_str(linkp)) {
                return (uint64_t)SYSCALL_ERR_FAULT;
            }
            uint32_t uid = cur ? cur->uid : 0U;
            uint32_t gid = cur ? cur->gid : 0U;
            return (uint64_t)vfs_symlink_at(cwd, target, linkp, uid, gid);
        }
        case SYS_READLINK: {
            const char *path = (const char *)(uintptr_t)regs->rdi;
            char *buf = (char *)(uintptr_t)regs->rsi;
            size_t bufsiz = (size_t)regs->rdx;
            if (!validate_user_str(path) || !validate_user_ptr(buf, bufsiz, 1)) {
                return (uint64_t)SYSCALL_ERR_FAULT;
            }
            return (uint64_t)vfs_readlink_at(cwd, path, buf, bufsiz);
        }
        case SYS_CHMOD: {
            const char *path = (const char *)(uintptr_t)regs->rdi;
            if (!validate_user_str(path)) {
                return (uint64_t)SYSCALL_ERR_FAULT;
            }
            return (uint64_t)vfs_chmod_at(cwd, path, (uint16_t)regs->rsi);
        }
        case SYS_GETUID:
            return cur ? (uint64_t)cur->uid : 0ULL;
        case SYS_GETGID:
            return cur ? (uint64_t)cur->gid : 0ULL;
        case SYS_SETUID:
            if (!cur) return (uint64_t)SYSCALL_ERR_PERM;
            if (cur->uid != 0 && cur->uid != (uint32_t)regs->rdi) {
                return (uint64_t)SYSCALL_ERR_PERM;
            }
            cur->uid = (uint32_t)regs->rdi;
            return 0ULL;
        case SYS_SETGID:
            if (!cur) return (uint64_t)SYSCALL_ERR_PERM;
            if (cur->uid != 0 && cur->gid != (uint32_t)regs->rdi) {
                return (uint64_t)SYSCALL_ERR_PERM;
            }
            cur->gid = (uint32_t)regs->rdi;
            return 0ULL;
        case SYS_YIELD:
            sched_yield();
            return 0ULL;
        case SYS_REBOOT:
            if (cur && cur->uid != 0) {
                return (uint64_t)SYSCALL_ERR_PERM;
            }
            if (regs->rdi == 0x4321FEDCU) {
                power_shutdown();
            }
            power_reboot();
            return 0ULL;
        case SYS_GETDENTS: {
            struct vfs_dirent *out = (struct vfs_dirent *)(uintptr_t)regs->rsi;
            size_t max_e = (size_t)regs->rdx;
            if (max_e > 0 && !validate_user_ptr(out, max_e * sizeof(*out), 1)) {
                return (uint64_t)SYSCALL_ERR_FAULT;
            }
            return (uint64_t)vfs_getdents((int)regs->rdi, out, max_e);
        }
        case SYS_GETPROCS: {
            struct proc_info *out = (struct proc_info *)(uintptr_t)regs->rdi;
            size_t max_c = (size_t)regs->rsi;
            if (max_c > 0 && !validate_user_ptr(out, max_c * sizeof(*out), 1)) {
                return (uint64_t)SYSCALL_ERR_FAULT;
            }
            return (uint64_t)proc_getprocs(out, max_c);
        }
        default:
            return (uint64_t)SYSCALL_ERR_NOSYS;
    }
}
