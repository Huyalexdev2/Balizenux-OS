#include <stdio.h>
#include <unistd.h>

int main(int argc, char **argv) {
    int rc = 0;
    for (int i = 1; i < argc; i++) {
        if (rmdir(argv[i]) != 0) {
            perror(argv[i]);
            rc = 1;
        }
    }
    return rc;
}
