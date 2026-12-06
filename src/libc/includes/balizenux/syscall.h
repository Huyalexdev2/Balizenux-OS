#ifndef _BALIZENUX_SYSCALL_H
#define _BALIZENUX_SYSCALL_H

#include <stdint.h>
#include <stddef.h>

#define __NR_read     0
#define __NR_write    1
#define __NR_open     2
#define __NR_close    3
#define __NR_stat     4
#define __NR_fstat    5
#define __NR_lstat    6
#define __NR_lseek    8
#define __NR_mmap     9
#define __NR_munmap   11
#define __NR_brk      12
#define __NR_ioctl    16
#define __NR_pipe     22
#define __NR_dup      32
#define __NR_dup2     33
#define __NR_getpid   39
#define __NR_fork     57
#define __NR_execve   59
#define __NR_exit     60
#define __NR_waitpid  61
#define __NR_kill     62
#define __NR_uname    63
#define __NR_getcwd   79
#define __NR_chdir    80
#define __NR_rename   82
#define __NR_mkdir    83
#define __NR_rmdir    84
#define __NR_link     86
#define __NR_unlink   87
#define __NR_symlink  88
#define __NR_readlink 89
#define __NR_chmod    90
#define __NR_getuid   102
#define __NR_getgid   104
#define __NR_setuid   105
#define __NR_setgid   106
#define __NR_getppid  110
#define __NR_yield    158
#define __NR_reboot   169
#define __NR_getdents 217
#define __NR_getprocs 300

struct utsname {
    char sysname[65];
    char nodename[65];
    char release[65];
    char version[65];
    char machine[65];
};

struct proc_info_user {
    uint32_t pid;
    uint32_t ppid;
    uint32_t uid;
    uint32_t state;
    char name[64];
};

int uname(struct utsname *buf);
int getprocs(struct proc_info_user *buf, size_t max_count);
int sys_reboot(unsigned int cmd);

#endif
