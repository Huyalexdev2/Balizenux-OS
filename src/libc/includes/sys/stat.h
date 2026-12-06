#ifndef _SYS_STAT_H
#define _SYS_STAT_H

#include <sys/types.h>

#define S_IFMT   0170000U
#define S_IFREG  1U
#define S_IFDIR  2U
#define S_IFCHR  3U
#define S_IFIFO  4U
#define S_IFLNK  5U

#define S_ISREG(m)  ((m) == S_IFREG)
#define S_ISDIR(m)  ((m) == S_IFDIR)
#define S_ISCHR(m)  ((m) == S_IFCHR)
#define S_ISFIFO(m) ((m) == S_IFIFO)
#define S_ISLNK(m)  ((m) == S_IFLNK)

struct stat {
    uint32_t st_type;
    uint32_t st_mode;
    uint32_t st_uid;
    uint32_t st_gid;
    uint64_t st_size;
    uint32_t st_nlink;
};

int stat(const char *path, struct stat *st);
int lstat(const char *path, struct stat *st);
int fstat(int fd, struct stat *st);
int mkdir(const char *path, mode_t mode);
int chmod(const char *path, mode_t mode);

#endif
