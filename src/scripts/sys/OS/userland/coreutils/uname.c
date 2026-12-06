#include <stdio.h>
#include <string.h>
#include <stdint.h>
#include <sys/kernel/syscall.h>

static long sys_uname_call(struct utsname_k *buf) {
    long ret;
    __asm__ volatile (
        "syscall"
        : "=a"(ret)
        : "a"((uint64_t)SYS_UNAME), "D"(buf)
        : "rcx", "r11", "memory"
    );
    return ret;
}

int main(int argc, char **argv) {
    struct utsname_k u;
    memset(&u, 0, sizeof(u));
    if (sys_uname_call(&u) != 0) {
        strcpy(u.sysname, "xmize");
        strcpy(u.nodename, "balizenux");
        strcpy(u.machine, "x86_64");
    }
    strcpy(u.release, "0.2.0");
    strcpy(u.version, "xmize kernel 0.2.0");

    int s = 0, n = 0, r = 0, v = 0, m = 0;
    if (argc == 1) {
        s = 1;
    } else {
        for (int i = 1; i < argc; i++) {
            if (argv[i][0] == '-') {
                for (size_t j = 1; argv[i][j]; j++) {
                    if (argv[i][j] == 'a') s = n = r = v = m = 1;
                    else if (argv[i][j] == 's') s = 1;
                    else if (argv[i][j] == 'n') n = 1;
                    else if (argv[i][j] == 'r') r = 1;
                    else if (argv[i][j] == 'v') v = 1;
                    else if (argv[i][j] == 'm') m = 1;
                }
            }
        }
    }

    int first = 1;
    if (s) { printf("%s%s", first ? "" : " ", u.sysname); first = 0; }
    if (n) { printf("%s%s", first ? "" : " ", u.nodename); first = 0; }
    if (r) { printf("%s%s", first ? "" : " ", u.release); first = 0; }
    if (v) { printf("%s%s", first ? "" : " ", u.version); first = 0; }
    if (m) { printf("%s%s", first ? "" : " ", u.machine); first = 0; }
    putchar('\n');
    return 0;
}