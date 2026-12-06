#include <stdio.h>
#include <ctype.h>

static void wc_fp(FILE *fp, unsigned long *l, unsigned long *w, unsigned long *c) {
    int ch;
    int in_word = 0;
    *l = *w = *c = 0;
    while ((ch = fgetc(fp)) != EOF) {
        (*c)++;
        if (ch == '\n') (*l)++;
        if (isspace(ch)) {
            in_word = 0;
        } else if (!in_word) {
            in_word = 1;
            (*w)++;
        }
    }
}

static void print_counts(unsigned long l, unsigned long w, unsigned long c,
                         int show_l, int show_w, int show_c, const char *name) {
    if (show_l) printf("%7lu ", l);
    if (show_w) printf("%7lu ", w);
    if (show_c) printf("%7lu ", c);
    if (name) printf("%s", name);
    putchar('\n');
}

int main(int argc, char **argv) {
    int show_l = 0, show_w = 0, show_c = 0;
    int files = 0;
    unsigned long tl = 0, tw = 0, tc = 0;
    int rc = 0;
    for (int i = 1; i < argc; i++) {
        if (argv[i][0] == '-' && argv[i][1] != '\0') {
            for (size_t j = 1; argv[i][j]; j++) {
                if (argv[i][j] == 'l') show_l = 1;
                else if (argv[i][j] == 'w') show_w = 1;
                else if (argv[i][j] == 'c') show_c = 1;
            }
        }
    }
    if (!show_l && !show_w && !show_c) show_l = show_w = show_c = 1;

    for (int i = 1; i < argc; i++) {
        if (argv[i][0] == '-' && argv[i][1] != '\0') continue;
        files++;
        FILE *fp = fopen(argv[i], "r");
        if (!fp) {
            perror(argv[i]);
            rc = 1;
        } else {
            unsigned long l, w, c;
            wc_fp(fp, &l, &w, &c);
            fclose(fp);
            tl += l; tw += w; tc += c;
            print_counts(l, w, c, show_l, show_w, show_c, argv[i]);
        }
    }
    if (files == 0) {
        unsigned long l, w, c;
        wc_fp(stdin, &l, &w, &c);
        print_counts(l, w, c, show_l, show_w, show_c, NULL);
    } else if (files > 1) {
        print_counts(tl, tw, tc, show_l, show_w, show_c, "total");
    }
    return rc;
}
