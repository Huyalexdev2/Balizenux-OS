#include <stdio.h>
#include <string.h>
#include <stdint.h>
#include <sys/kernel/syscall.h>

#define BALIZENUX_REBOOT_POWEROFF 0ULL
#define BALIZENUX_REBOOT_RESTART  1ULL

static long sys_reboot_call(uint64_t mode) {
    long ret;
    __asm__ volatile (
        "syscall"
        : "=a"(ret)
        : "a"((uint64_t)SYS_REBOOT), "D"(mode), "S"(0ULL), "d"(0ULL)
        : "rcx", "r11", "memory"
    );
    return ret;
}

int main(int argc, char **argv) {
    uint64_t mode = BALIZENUX_REBOOT_POWEROFF;

    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "-r") == 0) {
            mode = BALIZENUX_REBOOT_RESTART;
        } else if (strcmp(argv[i], "-h") == 0 || strcmp(argv[i], "-p") == 0) {
            mode = BALIZENUX_REBOOT_POWEROFF;
        } else if (strcmp(argv[i], "now") == 0) {
            continue;
        } else if (argv[i][0] == '-') {
            fprintf(stderr, "shutdown: invalid option: %s\n", argv[i]);
            return 1;
        }
    }

    long ret = sys_reboot_call(mode);
    if (ret < 0) {
        fprintf(stderr, "shutdown: syscall failed (%ld)\n", ret);
        return 1;
    }

    return 0;
}