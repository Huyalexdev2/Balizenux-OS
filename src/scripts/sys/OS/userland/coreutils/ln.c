#include <stdio.h>
#include <string.h>
#include <unistd.h>

int main(int argc, char **argv) {
    int sym = 0;
    int i = 1;
    if (i < argc && strcmp(argv[i], "-s") == 0) {
        sym = 1;
        i++;
    }
    if (argc - i != 2) {
        fprintf(stderr, "usage: ln [-s] target link_name\n");
        return 1;
    }
    int rc = sym ? symlink(argv[i], argv[i + 1]) : link(argv[i], argv[i + 1]);
    if (rc != 0) {
        perror("ln");
        return 1;
    }
    return 0;
}
