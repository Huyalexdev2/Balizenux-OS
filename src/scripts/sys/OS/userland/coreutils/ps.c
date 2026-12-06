#include <stdio.h>
#include <balizenux/syscall.h>

static const char *state_name(uint32_t st) {
    switch (st) {
        case 1: return "READY";
        case 2: return "RUN";
        case 3: return "SLEEP";
        case 4: return "ZOMBIE";
        default: return "UNK";
    }
}

int main(void) {
    struct proc_info_user list[64];
    int n = getprocs(list, 64);
    if (n < 0) {
        perror("ps");
        return 1;
    }
    printf("  PID  PPID   UID STATE  CMD\n");
    for (int i = 0; i < n; i++) {
        printf("%5u %5u %5u %-6s %s\n", list[i].pid, list[i].ppid, list[i].uid, state_name(list[i].state), list[i].name);
    }
    return 0;
}
