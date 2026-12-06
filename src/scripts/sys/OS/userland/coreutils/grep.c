#include <stdio.h>
#include <string.h>
#include <ctype.h>

static int match_icase(const char *hay, const char *needle) {
    size_t nlen = strlen(needle);
    if (nlen == 0) return 1;
    for (size_t i = 0; hay[i]; i++) {
        size_t j = 0;
        while (j < nlen && hay[i + j] &&
               tolower((unsigned char)hay[i + j]) == tolower((unsigned char)needle[j])) {
            j++;
        }
        if (j == nlen) return 1;
    }
    return 0;
}

static int grep_fp(FILE *fp, const char *pat, const char *fname, int multi,
                   int icase, int invert, int show_num, int count_only) {
    char line[1024];
    int lno = 0;
    int matches = 0;
    while (fgets(line, sizeof(line), fp)) {
        lno++;
        size_t len = strlen(line);
        if (len > 0 && line[len - 1] == '\n') line[len - 1] = '\0';
        int hit = icase ? match_icase(line, pat) : (strstr(line, pat) != NULL);
        if (invert) hit = !hit;
        if (hit) {
            matches++;
            if (!count_only) {
                if (multi && fname) printf("%s:", fname);
                if (show_num) printf("%d:", lno);
                puts(line);
            }
        }
    }
    if (count_only) {
        if (multi && fname) printf("%s:", fname);
        printf("%d\n", matches);
    }
    return matches > 0 ? 0 : 1;
}

int main(int argc, char **argv) {
    int icase = 0, invert = 0, show_num = 0, count_only = 0;
    const char *pat = NULL;
    const char *files[64];
    int nfiles = 0;

    for (int i = 1; i < argc; i++) {
        if (!pat && argv[i][0] == '-' && argv[i][1] != '\0') {
            for (size_t j = 1; argv[i][j]; j++) {
                if (argv[i][j] == 'i') icase = 1;
                else if (argv[i][j] == 'v') invert = 1;
                else if (argv[i][j] == 'n') show_num = 1;
                else if (argv[i][j] == 'c') count_only = 1;
            }
        } else if (!pat) {
            pat = argv[i];
        } else if (nfiles < 64) {
            files[nfiles++] = argv[i];
        }
    }
    if (!pat) {
        fprintf(stderr, "usage: grep [-inv c] pattern [file...]\n");
        return 2;
    }
    if (nfiles == 0) {
        return grep_fp(stdin, pat, NULL, 0, icase, invert, show_num, count_only);
    }
    int any_match = 0;
    for (int i = 0; i < nfiles; i++) {
        FILE *fp = fopen(files[i], "r");
        if (!fp) {
            perror(files[i]);
        } else {
            if (grep_fp(fp, pat, files[i], nfiles > 1, icase, invert, show_num, count_only) == 0) {
                any_match = 1;
            }
            fclose(fp);
        }
    }
    return any_match ? 0 : 1;
}
