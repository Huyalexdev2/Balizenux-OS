#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static void put_esc(const char *s) {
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
                putchar(s[i]);
            }
        } else {
            putchar(s[i]);
        }
    }
}

int main(int argc, char **argv) {
    if (argc < 2) return 1;
    const char *fmt = argv[1];
    int argi = 2;
    for (size_t i = 0; fmt[i]; i++) {
        if (fmt[i] == '\\' && fmt[i + 1]) {
            char tmp[8] = { '\\', fmt[i + 1], 0 };
            if (fmt[i + 1] == '0') {
                size_t k = 2;
                while (k < 5 && fmt[i + k] >= '0' && fmt[i + k] <= '7') {
                    tmp[k] = fmt[i + k];
                    k++;
                }
                tmp[k] = '\0';
                i += k - 1;
            } else {
                i++;
            }
            put_esc(tmp);
            continue;
        }
        if (fmt[i] != '%') {
            putchar(fmt[i]);
            continue;
        }
        i++;
        if (fmt[i] == '%') {
            putchar('%');
            continue;
        }
        const char *arg = (argi < argc) ? argv[argi++] : "";
        if (fmt[i] == 's') {
            fputs(arg, stdout);
        } else if (fmt[i] == 'b') {
            put_esc(arg);
        } else if (fmt[i] == 'd' || fmt[i] == 'i') {
            printf("%ld", strtol(arg, NULL, 0));
        } else if (fmt[i] == 'u') {
            printf("%lu", strtoul(arg, NULL, 0));
        } else if (fmt[i] == 'x') {
            printf("%lx", strtoul(arg, NULL, 0));
        } else if (fmt[i] == 'X') {
            printf("%lX", strtoul(arg, NULL, 0));
        } else if (fmt[i] == 'o') {
            printf("%lo", strtoul(arg, NULL, 0));
        } else if (fmt[i] == 'c') {
            putchar(arg[0] ? arg[0] : '\0');
        } else {
            putchar('%');
            if (fmt[i]) putchar(fmt[i]);
        }
    }
    return 0;
}
