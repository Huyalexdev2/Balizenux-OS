#include <stddef.h>
#include "os.h"
#include "rootfs.h"
#include "kernel.h"
#include "sched.h"
#include "arch.h"
#include "power.h"
#include "serial.h"

void os_main(const struct boot_info *bi) {
    kmain(bi);

    kprintf("[OS] Balizenux OS starting system services...\n");
    os_rootfs_init(bi);
    os_config_init();

    char *const init_argv[] = {
        "/bin/bash",
        NULL
    };
    char *const init_envp[] = {
        "PATH=/bin:/usr/bin",
        "HOME=/root",
        "USER=root",
        "HOSTNAME=balizenux",
        "TERM=xterm-256color",
        "SHELL=/bin/bash",
        NULL
    };

    kprintf("[OS] Launching PID 1 (/bin/bash) as root in /root\n");
    int rc = proc_spawn_init("/bin/bash", init_argv, init_envp);
    kprintf("[ERR] Failed to spawn /bin/bash (rc=%d)\n", rc);
    power_shutdown();
}
