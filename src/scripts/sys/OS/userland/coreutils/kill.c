#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <signal.h>

static int parse_sig(const char *s) {
    if (strcmp(s, "KILL") == 0 || strcmp(s, "SIGKILL") == 0) return SIGKILL;
    if (strcmp(s, "TERM") == 0 || strcmp(s, "SIGTERM") == 0) return SIGTERM;
    if (strcmp(s, "INT") == 0 || strcmp(s, "SIGINT") == 0) return SIGINT;
    return atoi(s);
}

int main(int argc, char **argv) {
    int sig = SIGTERM;
    int i = 1;
    if (i < argc && argv[i][0] == '-' && argv[i][1] != '\0') {
        sig = parse_sig(argv[i] + 1);
        i++;
    }
    if (i >= argc) {
        fprintf(stderr, "usage: kill [-sig] pid...\n");
        return 1;
    }
    int rc = 0;
    for (; i < argc; i++) {
        pid_t pid = (pid_t)atoi(argv[i]);
        if (kill(pid, sig) != 0) {
            perror("kill");
            rc = 1;
        }
    }
    return rc;
}
