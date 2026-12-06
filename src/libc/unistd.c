#include "unistd.h"
#include "vfs.h"
#include "sched.h"

ssize_t read(int fd, void *buf, size_t count) {
    return vfs_read(fd, buf, count);
}

ssize_t write(int fd, const void *buf, size_t count) {
    return vfs_write(fd, buf, count);
}

int open(const char *path, int flags) {
    return vfs_open(path, (uint32_t)flags);
}

int close(int fd) {
    return vfs_close(fd);
}

pid_t getpid(void) {
    struct thread *cur = sched_current();
    return cur ? (pid_t)cur->id : 0;
}

uid_t getuid(void) {
    struct thread *cur = sched_current();
    return cur ? (uid_t)cur->uid : 0;
}

void _exit(int status) {
    (void)status;
    struct thread *cur = sched_current();
    if (cur) {
        cur->state = THREAD_BLOCKED;
        sched_yield();
    }
    for (;;) {
        __asm__ volatile ("cli; hlt");
    }
}
