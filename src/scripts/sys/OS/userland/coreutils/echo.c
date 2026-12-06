#include <stdio.h>
#include <string.h>

static void print_escaped(const char *s) {
    for (size_t i = 0; s[i]; i++) {
        if (s[i] == '\\' && s[i + 1]) {
            i++;
            if (s[i] == 'n') putchar('\n');
            else if (s[i] == 't') putchar('\t');
            else if (s[i] == 'r') putchar('\r');
            else if (s[i] == 'e') putchar('\033');
            else if (s[i] == '\\') putchar('\\');
            else if (s[i] == '0') {
                unsigned int v = 0;
                for (int k = 0; k < 3 && s[i + 1] >= '0' && s[i + 1] <= '7'; k++) {
                    v = (v << 3) | (unsigned int)(s[++i] - '0');
                }
                putchar((int)v);
            } else {
                putchar('\\');
                putchar(s[i]);
            }
        } else {
            putchar(s[i]);
        }
    }
}

int main(int argc, char **argv) {
    int newline = 1;
    int interp = 0;
    int i = 1;
    while (i < argc && argv[i][0] == '-' && argv[i][1] != '\0') {
        int valid = 1;
        for (size_t j = 1; argv[i][j]; j++) {
            if (argv[i][j] != 'n' && argv[i][j] != 'e' && argv[i][j] != 'E') {
                valid = 0;
                break;
            }
        }
        if (!valid) break;
        for (size_t j = 1; argv[i][j]; j++) {
            if (argv[i][j] == 'n') newline = 0;
            else if (argv[i][j] == 'e') interp = 1;
            else if (argv[i][j] == 'E') interp = 0;
        }
        i++;
    }
    for (int first = 1; i < argc; i++, first = 0) {
        if (!first) putchar(' ');
        if (interp) print_escaped(argv[i]);
        else fputs(argv[i], stdout);
    }
    if (newline) putchar('\n');
    return 0;
}
