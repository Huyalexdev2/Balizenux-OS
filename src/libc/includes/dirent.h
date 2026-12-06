#ifndef _DIRENT_H
#define _DIRENT_H

#include <stdint.h>
#include <stddef.h>

struct dirent {
    uint32_t d_type;
    char d_name[128];
};

typedef struct {
    int fd;
    size_t pos;
    size_t len;
    struct dirent buf[32];
} DIR;

DIR *opendir(const char *path);
struct dirent *readdir(DIR *dirp);
int closedir(DIR *dirp);

#endif
