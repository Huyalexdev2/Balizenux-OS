#include <stdarg.h>
#include "unistd.h"
#include "fcntl.h"
#include "sys/stat.h"
#include "sys/wait.h"
#include "termios.h"
#include "signal.h"
#include "balizenux/syscall.h"
#include "errno.h"
#include "stdlib.h"
#include "string.h"

static inline int64_t __syscall0(uint64_t n) {
    int64_t ret;
    __asm__ volatile ("syscall" : "=a"(ret) : "a"(n) : "rcx", "r11", "memory");
    return ret;
}

static inline int64_t __syscall1(uint64_t n, uint64_t a1) {
    int64_t ret;
    __asm__ volatile ("syscall" : "=a"(ret) : "a"(n), "D"(a1) : "rcx", "r11", "memory");
    return ret;
}

static inline int64_t __syscall2(uint64_t n, uint64_t a1, uint64_t a2) {
    int64_t ret;
    __asm__ volatile ("syscall" : "=a"(ret) : "a"(n), "D"(a1), "S"(a2) : "rcx", "r11", "memory");
    return ret;
}

static inline int64_t __syscall3(uint64_t n, uint64_t a1, uint64_t a2, uint64_t a3) {
    int64_t ret;
    __asm__ volatile ("syscall" : "=a"(ret) : "a"(n), "D"(a1), "S"(a2), "d"(a3) : "rcx", "r11", "memory");
    return ret;
}

static inline int64_t __syscall4(uint64_t n, uint64_t a1, uint64_t a2, uint64_t a3, uint64_t a4) {
    int64_t ret;
    register uint64_t r10 __asm__("r10") = a4;
    __asm__ volatile ("syscall" : "=a"(ret) : "a"(n), "D"(a1), "S"(a2), "d"(a3), "r"(r10) : "rcx", "r11", "memory");
    return ret;
}

static int64_t sys_ret(int64_t r) {
    if (r < 0 && r >= -4095) {
        errno = (int)(-r);
        return -1;
    }
    return r;
}

ssize_t read(int fd, void *buf, size_t count) {
    return (ssize_t)sys_ret(__syscall3(__NR_read, (uint64_t)fd, (uint64_t)(uintptr_t)buf, (uint64_t)count));
}

ssize_t write(int fd, const void *buf, size_t count) {
    return (ssize_t)sys_ret(__syscall3(__NR_write, (uint64_t)fd, (uint64_t)(uintptr_t)buf, (uint64_t)count));
}

int open(const char *path, int flags, ...) {
    mode_t mode = 0644;
    if (flags & O_CREAT) {
        va_list ap;
        va_start(ap, flags);
        mode = (mode_t)va_arg(ap, unsigned int);
        va_end(ap);
    }
    return (int)sys_ret(__syscall3(__NR_open, (uint64_t)(uintptr_t)path, (uint64_t)flags, (uint64_t)mode));
}

int close(int fd) {
    return (int)sys_ret(__syscall1(__NR_close, (uint64_t)fd));
}

off_t lseek(int fd, off_t offset, int whence) {
    return (off_t)sys_ret(__syscall3(__NR_lseek, (uint64_t)fd, (uint64_t)offset, (uint64_t)whence));
}

int dup(int oldfd) {
    return (int)sys_ret(__syscall1(__NR_dup, (uint64_t)oldfd));
}

int dup2(int oldfd, int newfd) {
    return (int)sys_ret(__syscall2(__NR_dup2, (uint64_t)oldfd, (uint64_t)newfd));
}

int pipe(int pipefd[2]) {
    return (int)sys_ret(__syscall1(__NR_pipe, (uint64_t)(uintptr_t)pipefd));
}

pid_t fork(void) {
    return (pid_t)sys_ret(__syscall0(__NR_fork));
}

int execve(const char *pathname, char *const argv[], char *const envp[]) {
    return (int)sys_ret(__syscall3(__NR_execve, (uint64_t)(uintptr_t)pathname, (uint64_t)(uintptr_t)argv, (uint64_t)(uintptr_t)envp));
}

int execv(const char *pathname, char *const argv[]) {
    return execve(pathname, argv, environ);
}

int execvp(const char *file, char *const argv[]) {
    if (!file || !file[0]) {
        errno = ENOENT;
        return -1;
    }
    if (strchr(file, '/')) {
        return execve(file, argv, environ);
    }
    const char *path_env = getenv("PATH");
    if (!path_env) {
        path_env = "/bin:/usr/bin";
    }
    char full[256];
    const char *p = path_env;
    while (*p) {
        const char *colon = strchr(p, ':');
        size_t dlen = colon ? (size_t)(colon - p) : strlen(p);
        if (dlen + 1 + strlen(file) + 1 < sizeof(full)) {
            if (dlen == 0) {
                strcpy(full, file);
            } else {
                memcpy(full, p, dlen);
                full[dlen] = '/';
                strcpy(full + dlen + 1, file);
            }
            struct stat st;
            if (stat(full, &st) == 0 && !S_ISDIR(st.st_type)) {
                execve(full, argv, environ);
            }
        }
        if (!colon) break;
        p = colon + 1;
    }
    errno = ENOENT;
    return -1;
}

pid_t waitpid(pid_t pid, int *status, int options) {
    return (pid_t)sys_ret(__syscall3(__NR_waitpid, (uint64_t)(int64_t)pid, (uint64_t)(uintptr_t)status, (uint64_t)options));
}

pid_t wait(int *status) {
    return waitpid(-1, status, 0);
}

pid_t getpid(void) {
    return (pid_t)__syscall0(__NR_getpid);
}

pid_t getppid(void) {
    return (pid_t)__syscall0(__NR_getppid);
}

uid_t getuid(void) {
    return (uid_t)__syscall0(__NR_getuid);
}

gid_t getgid(void) {
    return (gid_t)__syscall0(__NR_getgid);
}

int setuid(uid_t uid) {
    return (int)sys_ret(__syscall1(__NR_setuid, (uint64_t)uid));
}

int setgid(gid_t gid) {
    return (int)sys_ret(__syscall1(__NR_setgid, (uint64_t)gid));
}

int chdir(const char *path) {
    return (int)sys_ret(__syscall1(__NR_chdir, (uint64_t)(uintptr_t)path));
}

char *getcwd(char *buf, size_t size) {
    int64_t r = sys_ret(__syscall2(__NR_getcwd, (uint64_t)(uintptr_t)buf, (uint64_t)size));
    if (r < 0) {
        return NULL;
    }
    return buf;
}

int stat(const char *path, struct stat *st) {
    return (int)sys_ret(__syscall2(__NR_stat, (uint64_t)(uintptr_t)path, (uint64_t)(uintptr_t)st));
}

int lstat(const char *path, struct stat *st) {
    return (int)sys_ret(__syscall2(__NR_lstat, (uint64_t)(uintptr_t)path, (uint64_t)(uintptr_t)st));
}

int fstat(int fd, struct stat *st) {
    return (int)sys_ret(__syscall2(__NR_fstat, (uint64_t)fd, (uint64_t)(uintptr_t)st));
}

int mkdir(const char *path, mode_t mode) {
    return (int)sys_ret(__syscall2(__NR_mkdir, (uint64_t)(uintptr_t)path, (uint64_t)mode));
}

int chmod(const char *path, mode_t mode) {
    return (int)sys_ret(__syscall2(__NR_chmod, (uint64_t)(uintptr_t)path, (uint64_t)mode));
}

int unlink(const char *pathname) {
    return (int)sys_ret(__syscall1(__NR_unlink, (uint64_t)(uintptr_t)pathname));
}

int rmdir(const char *pathname) {
    return (int)sys_ret(__syscall1(__NR_rmdir, (uint64_t)(uintptr_t)pathname));
}

int link(const char *oldpath, const char *newpath) {
    return (int)sys_ret(__syscall2(__NR_link, (uint64_t)(uintptr_t)oldpath, (uint64_t)(uintptr_t)newpath));
}

int symlink(const char *target, const char *linkpath) {
    return (int)sys_ret(__syscall2(__NR_symlink, (uint64_t)(uintptr_t)target, (uint64_t)(uintptr_t)linkpath));
}

ssize_t readlink(const char *pathname, char *buf, size_t bufsiz) {
    return (ssize_t)sys_ret(__syscall3(__NR_readlink, (uint64_t)(uintptr_t)pathname, (uint64_t)(uintptr_t)buf, (uint64_t)bufsiz));
}

int kill(pid_t pid, int sig) {
    return (int)sys_ret(__syscall2(__NR_kill, (uint64_t)(int64_t)pid, (uint64_t)sig));
}

int ioctl(int fd, unsigned long request, ...) {
    va_list ap;
    va_start(ap, request);
    void *arg = va_arg(ap, void *);
    va_end(ap);
    return (int)sys_ret(__syscall3(__NR_ioctl, (uint64_t)fd, (uint64_t)request, (uint64_t)(uintptr_t)arg));
}

int tcgetattr(int fd, struct termios *termios_p) {
    return ioctl(fd, TCGETS, termios_p);
}

int tcsetattr(int fd, int optional_actions, const struct termios *termios_p) {
    unsigned long req = TCSETS;
    if (optional_actions == TCSAFLUSH) req = TCSETSF;
    else if (optional_actions == TCSADRAIN) req = TCSETSW;
    return ioctl(fd, req, (void *)termios_p);
}

int isatty(int fd) {
    struct termios t;
    return tcgetattr(fd, &t) == 0 ? 1 : 0;
}

int access(const char *pathname, int mode) {
    (void)mode;
    struct stat st;
    return stat(pathname, &st);
}

int brk(void *addr) {
    uint64_t r = (uint64_t)__syscall1(__NR_brk, (uint64_t)(uintptr_t)addr);
    if (addr != NULL && r < (uint64_t)(uintptr_t)addr) {
        errno = ENOMEM;
        return -1;
    }
    return 0;
}

void *sbrk(intptr_t increment) {
    uint64_t cur = (uint64_t)__syscall1(__NR_brk, 0);
    if (increment == 0) {
        return (void *)(uintptr_t)cur;
    }
    uint64_t target = (uint64_t)((int64_t)cur + (int64_t)increment);
    uint64_t next = (uint64_t)__syscall1(__NR_brk, target);
    if (next != target) {
        errno = ENOMEM;
        return (void *)-1;
    }
    return (void *)(uintptr_t)cur;
}

__attribute__((weak))
int sched_yield(void) {
    return (int)__syscall0(__NR_yield);
}

unsigned int sleep(unsigned int seconds) {
    for (unsigned int s = 0; s < seconds; s++) {
        for (int i = 0; i < 100; i++) {
            sched_yield();
        }
    }
    return 0;
}

int usleep(unsigned int usec) {
    (void)usec;
    sched_yield();
    return 0;
}

int uname(struct utsname *buf) {
    return (int)sys_ret(__syscall1(__NR_uname, (uint64_t)(uintptr_t)buf));
}

int getprocs(struct proc_info_user *buf, size_t max_count) {
    return (int)sys_ret(__syscall2(__NR_getprocs, (uint64_t)(uintptr_t)buf, (uint64_t)max_count));
}

int sys_reboot(unsigned int cmd) {
    return (int)sys_ret(__syscall1(__NR_reboot, (uint64_t)cmd));
}

int __sys_getdents(int fd, void *buf, size_t max_entries) {
    return (int)sys_ret(__syscall3(__NR_getdents, (uint64_t)fd, (uint64_t)(uintptr_t)buf, (uint64_t)max_entries));
}

void *__sys_mmap(void *addr, size_t len, unsigned long prot, unsigned long flags) {
    int64_t r = __syscall4(__NR_mmap, (uint64_t)(uintptr_t)addr, (uint64_t)len, (uint64_t)prot, (uint64_t)flags);
    if (r < 0 && r >= -4095) {
        errno = (int)(-r);
        return (void *)-1;
    }
    return (void *)(uintptr_t)r;
}

int __sys_rename(const char *oldpath, const char *newpath) {
    return (int)sys_ret(__syscall2(__NR_rename, (uint64_t)(uintptr_t)oldpath, (uint64_t)(uintptr_t)newpath));
}

void _exit(int status) {
    __syscall1(__NR_exit, (uint64_t)(int64_t)status);
    for (;;) {}
}
