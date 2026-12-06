#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static void head_fp(FILE *fp, int nlines) {
    char buf[1024];
    int count = 0;
    while (count < nlines && fgets(buf, sizeof(buf), fp)) {
        fputs(buf, stdout);
        count++;
    }
}

int main(int argc, char **argv) {
    int nlines = 10;
    int files = 0;
    int rc = 0;
    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "-n") == 0 && i + 1 < argc) {
            nlines = atoi(argv[++i]);
        } else if (argv[i][0] == '-' && argv[i][1] >= '0' && argv[i][1] <= '9') {
            nlines = atoi(argv[i] + 1);
        } else {
            files++;
            FILE *fp = fopen(argv[i], "r");
            if (!fp) {
                perror(argv[i]);
                rc = 1;
            } else {
                head_fp(fp, nlines);
                fclose(fp);
            }
        }
    }
    if (files == 0) {
        head_fp(stdin, nlines);
    }
    return rc;
}
