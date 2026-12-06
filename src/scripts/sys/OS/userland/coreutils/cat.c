#include <stdio.h>
#include <string.h>
#include <unistd.h>
#include <fcntl.h>

static int cat_fd(int fd, int number_lines, int *line_no, int *at_sol) {
    char buf[1024];
    ssize_t n;
    while ((n = read(fd, buf, sizeof(buf))) > 0) {
        if (!number_lines) {
            write(1, buf, (size_t)n);
            continue;
        }
        for (ssize_t i = 0; i < n; i++) {
            if (*at_sol) {
                printf("%6d\t", (*line_no)++);
                *at_sol = 0;
            }
            putchar(buf[i]);
            if (buf[i] == '\n') {
                *at_sol = 1;
            }
        }
    }
    return n < 0 ? 1 : 0;
}

int main(int argc, char **argv) {
    int number_lines = 0;
    int files = 0;
    int line_no = 1;
    int at_sol = 1;
    int rc = 0;

    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "-n") == 0) {
            number_lines = 1;
            continue;
        }
        files++;
        if (strcmp(argv[i], "-") == 0) {
            rc |= cat_fd(0, number_lines, &line_no, &at_sol);
        } else {
            int fd = open(argv[i], O_RDONLY);
            if (fd < 0) {
                perror(argv[i]);
                rc = 1;
            } else {
                rc |= cat_fd(fd, number_lines, &line_no, &at_sol);
                close(fd);
            }
        }
    }
    if (files == 0) {
        rc |= cat_fd(0, number_lines, &line_no, &at_sol);
    }
    return rc;
}
