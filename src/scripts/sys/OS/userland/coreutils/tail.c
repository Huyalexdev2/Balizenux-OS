#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static void tail_fp(FILE *fp, int nlines) {
    if (nlines <= 0) return;
    char **ring = (char **)calloc((size_t)nlines, sizeof(char *));
    if (!ring) return;
    char buf[1024];
    int total = 0;
    while (fgets(buf, sizeof(buf), fp)) {
        int slot = total % nlines;
        if (ring[slot]) free(ring[slot]);
        ring[slot] = strdup(buf);
        total++;
    }
    int start = total > nlines ? total - nlines : 0;
    for (int i = start; i < total; i++) {
        fputs(ring[i % nlines], stdout);
    }
    for (int i = 0; i < nlines; i++) {
        if (ring[i]) free(ring[i]);
    }
    free(ring);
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
                tail_fp(fp, nlines);
                fclose(fp);
            }
        }
    }
    if (files == 0) {
        tail_fp(stdin, nlines);
    }
    return rc;
}
