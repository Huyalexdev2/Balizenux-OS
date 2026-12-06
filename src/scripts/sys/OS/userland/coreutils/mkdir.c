#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <errno.h>

static int make_parents(const char *path) {
    char tmp[256];
    size_t len = strlen(path);
    if (len == 0 || len >= sizeof(tmp)) return -1;
    strcpy(tmp, path);
    for (size_t i = 1; i < len; i++) {
        if (tmp[i] == '/') {
            tmp[i] = '\0';
            if (mkdir(tmp, 0755) != 0 && errno != EEXIST) {
                return -1;
            }
            tmp[i] = '/';
        }
    }
    if (mkdir(tmp, 0755) != 0 && errno != EEXIST) {
        return -1;
    }
    return 0;
}

int main(int argc, char **argv) {
    int pflag = 0;
    int rc = 0;
    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "-p") == 0) {
            pflag = 1;
            continue;
        }
        if (pflag) {
            if (make_parents(argv[i]) != 0) {
                perror(argv[i]);
                rc = 1;
            }
        } else {
            if (mkdir(argv[i], 0755) != 0) {
                perror(argv[i]);
                rc = 1;
            }
        }
    }
    return rc;
}
