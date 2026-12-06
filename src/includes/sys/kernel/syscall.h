#ifndef BALIZENUX_SYSCALL_H
#define BALIZENUX_SYSCALL_H

#include <stdint.h>
#include <stddef.h>

#define SYS_READ     0U
#define SYS_WRITE    1U
#define SYS_OPEN     2U
#define SYS_CLOSE    3U
#define SYS_STAT     4U
#define SYS_FSTAT    5U
#define SYS_LSTAT    6U
#define SYS_LSEEK    8U
#define SYS_MMAP     9U
#define SYS_MUNMAP   11U
#define SYS_BRK      12U
#define SYS_IOCTL    16U
#define SYS_PIPE     22U
#define SYS_DUP      32U
#define SYS_DUP2     33U
#define SYS_GETPID   39U
#define SYS_FORK     57U
#define SYS_EXECVE   59U
#define SYS_EXIT     60U
#define SYS_WAITPID  61U
#define SYS_KILL     62U
#define SYS_UNAME    63U
#define SYS_GETCWD   79U
#define SYS_CHDIR    80U
#define SYS_RENAME   82U
#define SYS_MKDIR    83U
#define SYS_RMDIR    84U
#define SYS_LINK     86U
#define SYS_UNLINK   87U
#define SYS_SYMLINK  88U
#define SYS_READLINK 89U
#define SYS_CHMOD    90U
#define SYS_GETUID   102U
#define SYS_GETGID   104U
#define SYS_SETUID   105U
#define SYS_SETGID   106U
#define SYS_GETPPID  110U
#define SYS_YIELD    158U
#define SYS_REBOOT   169U
#define SYS_GETDENTS 217U
#define SYS_GETPROCS 300U

#define SYSCALL_ERR_PERM   (-1LL)
#define SYSCALL_ERR_NOENT  (-2LL)
#define SYSCALL_ERR_BADF   (-9LL)
#define SYSCALL_ERR_FAULT  (-14LL)
#define SYSCALL_ERR_INVAL  (-22LL)
#define SYSCALL_ERR_NOSYS  (-38LL)

struct syscall_regs {
    uint64_t r10;
    uint64_t r9;
    uint64_t r8;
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
    uint64_t rip;
    uint64_t cs;
    uint64_t rflags;
    uint64_t user_rsp;
    uint64_t ss;
};

struct utsname_k {
    char sysname[65];
    char nodename[65];
    char release[65];
    char version[65];
    char machine[65];
};

void syscall_init(void);
uint64_t syscall_dispatch(struct syscall_regs *regs);

#endif
