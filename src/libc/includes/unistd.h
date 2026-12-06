#ifndef _LIBC_UNISTD_H
#define _LIBC_UNISTD_H

#include <stdint.h>
#include <stddef.h>

typedef int64_t ssize_t;
typedef uint32_t pid_t;
typedef uint32_t uid_t;

ssize_t read(int fd, void *buf, size_t count);
ssize_t write(int fd, const void *buf, size_t count);
int open(const char *path, int flags);
int close(int fd);
pid_t getpid(void);
uid_t getuid(void);
void _exit(int status) __attribute__((noreturn));

#endif
