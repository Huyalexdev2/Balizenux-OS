#include <stdio.h>
#include <string.h>
#include <sys/stat.h>

int main(int argc, char **argv) {
    if (argc < 3) {
        fprintf(stderr, "usage: mv src... dst\n");
        return 1;
    }
    const char *dst = argv[argc - 1];
    struct stat dst_st;
    int dst_is_dir = (stat(dst, &dst_st) == 0 && S_ISDIR(dst_st.st_type));
    int rc = 0;
    for (int i = 1; i < argc - 1; i++) {
        if (dst_is_dir) {
            const char *base = strrchr(argv[i], '/');
            base = base ? base + 1 : argv[i];
            char target[512];
            snprintf(target, sizeof(target), "%s/%s", strcmp(dst, "/") == 0 ? "" : dst, base);
            if (rename(argv[i], target) != 0) {
                perror(argv[i]);
                rc = 1;
            }
        } else {
            if (rename(argv[i], dst) != 0) {
                perror(argv[i]);
                rc = 1;
            }
        }
    }
    return rc;
}
