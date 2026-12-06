#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

int main(int argc, char **argv) {
    int i = 1;
    while (i < argc && strchr(argv[i], '=') != NULL) {
        char *eq = strchr(argv[i], '=');
        *eq = '\0';
        setenv(argv[i], eq + 1, 1);
        *eq = '=';
        i++;
    }
    if (i < argc) {
        execvp(argv[i], argv + i);
        perror(argv[i]);
        return 127;
    }
    if (environ) {
        for (size_t j = 0; environ[j]; j++) {
            puts(environ[j]);
        }
    }
    return 0;
}
