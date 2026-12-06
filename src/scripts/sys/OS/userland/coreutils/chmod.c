#include <stdio.h>
#include <stdlib.h>
#include <sys/stat.h>

int main(int argc, char **argv) {
    if (argc < 3) {
        fprintf(stderr, "usage: chmod mode file...\n");
        return 1;
    }
    mode_t mode = 0;
    if (argv[1][0] >= '0' && argv[1][0] <= '7') {
        mode = (mode_t)strtoul(argv[1], NULL, 8);
    } else {
        mode = 0755;
    }
    int rc = 0;
    for (int i = 2; i < argc; i++) {
        if (chmod(argv[i], mode) != 0) {
            perror(argv[i]);
            rc = 1;
        }
    }
    return rc;
}
