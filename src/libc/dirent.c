#include "dirent.h"
#include "fcntl.h"
#include "unistd.h"
#include "stdlib.h"
#include "string.h"

extern int __sys_getdents(int fd, void *buf, size_t max_entries);

DIR *opendir(const char *path) {
    int fd = open(path, O_RDONLY);
    if (fd < 0) {
        return NULL;
    }
    DIR *d = (DIR *)malloc(sizeof(DIR));
    if (!d) {
        close(fd);
        return NULL;
    }
    d->fd = fd;
    d->pos = 0;
    d->len = 0;
    return d;
}

struct dirent *readdir(DIR *dirp) {
    if (!dirp) return NULL;
    if (dirp->pos >= dirp->len) {
        int n = __sys_getdents(dirp->fd, dirp->buf, 32);
        if (n <= 0) {
            return NULL;
        }
        dirp->pos = 0;
        dirp->len = (size_t)n;
    }
    return &dirp->buf[dirp->pos++];
}

int closedir(DIR *dirp) {
    if (!dirp) return -1;
    int rc = close(dirp->fd);
    free(dirp);
    return rc;
}
