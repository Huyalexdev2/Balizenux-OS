#include <stdint.h>
#include <stddef.h>
#include "sched.h"
#include "syscall.h"
#include "elf.h"
#include "pmm.h"
#include "vmm.h"
#include "tss.h"
#include "heap.h"
#include "serial.h"
#include "string.h"

#define KSTACK_VIRT_BASE 0xFFFFFFFFA0000000ULL
#define KSTACK_STRIDE    0x0000000000010000ULL
#define USER_MMAP_BASE   0x0000400000000000ULL

extern void context_switch(uint64_t *old_rsp, uint64_t new_rsp);
extern void fork_return_trampoline(void);

static struct process procs[MAX_PROCS];
static int current_idx = -1;
static uint32_t next_pid = 1;

static int alloc_kstack_for_slot(int slot, uint64_t *out_base, uint64_t *out_top) {
    if (procs[slot].kstack_base != 0) {
        *out_base = procs[slot].kstack_base;
        *out_top = procs[slot].kstack_top;
        return 0;
    }
    uint64_t *kpml4 = vmm_get_kernel_pml4();
    uint64_t base = KSTACK_VIRT_BASE + ((uint64_t)slot * KSTACK_STRIDE);
    for (size_t p = 0; p < KSTACK_PAGES; p++) {
        uint64_t phys = pmm_alloc_zero_page();
        if (phys == 0 || vmm_map_page(kpml4, base + p * PAGE_SIZE, phys, PTE_RW | PTE_NO_EXEC) != 0) {
            if (phys) pmm_free_page(phys);
            return -12;
        }
    }
    *out_base = base;
    *out_top = base + KSTACK_PAGES * PAGE_SIZE;
    return 0;
}

static const char *path_basename(const char *path) {
    const char *slash = strrchr(path, '/');
    return slash ? slash + 1 : path;
}

void sched_init(void) {
    memset(procs, 0, sizeof(procs));
    procs[0].pid = 0;
    procs[0].ppid = 0;
    procs[0].state = PROC_RUNNING;
    procs[0].uid = 0;
    procs[0].gid = 0;
    procs[0].caps = 0xFFFFFFFFU;
    strcpy(procs[0].cwd, "/");
    strcpy(procs[0].name, "kernel");
    current_idx = 0;
    kprintf("[OK] Scheduler initialized\n");
}

struct process *proc_current(void) {
    if (current_idx < 0 || current_idx >= (int)MAX_PROCS) {
        return NULL;
    }
    return &procs[current_idx];
}

static int pick_next_proc(int from_idx) {
    for (size_t offset = 1; offset <= MAX_PROCS; offset++) {
        int idx = (from_idx + (int)offset) % (int)MAX_PROCS;
        if (idx == 0) {
            continue;
        }
        if (procs[idx].state == PROC_READY) {
            return idx;
        }
    }
    if (procs[from_idx].state == PROC_RUNNING || procs[from_idx].state == PROC_READY) {
        return from_idx;
    }
    return 0;
}

static void switch_to_idx(int prev, int next) {
    if (next == prev) {
        return;
    }
    if (procs[prev].state == PROC_RUNNING) {
        procs[prev].state = PROC_READY;
    }
    procs[next].state = PROC_RUNNING;
    current_idx = next;

    if (procs[next].kstack_top != 0) {
        tss_set_rsp0(procs[next].kstack_top);
    }
    uint64_t next_cr3 = procs[next].pml4_phys ? procs[next].pml4_phys : vmm_get_kernel_pml4_phys();
    uint64_t prev_cr3 = procs[prev].pml4_phys ? procs[prev].pml4_phys : vmm_get_kernel_pml4_phys();
    if (next_cr3 != prev_cr3) {
        vmm_switch_pml4(next_cr3);
    }
    context_switch(&procs[prev].rsp, procs[next].rsp);
}

void sched_yield(void) {
    if (current_idx < 0) {
        return;
    }
    int prev = current_idx;
    int next = pick_next_proc(prev);
    switch_to_idx(prev, next);
}

void sched_tick(void) {
    if (current_idx < 0) {
        return;
    }
    int next = pick_next_proc(current_idx);
    if (next != current_idx) {
        switch_to_idx(current_idx, next);
    }
}

int proc_spawn_init(const char *path, char *const argv[], char *const envp[]) {
    struct vfs_node *node = vfs_lookup_at("/", path, 1);
    if (!node || node->type != VFS_FILE || !node->data) {
        return -2;
    }

    int argc = 0;
    while (argv && argv[argc]) argc++;
    int envc = 0;
    while (envp && envp[envc]) envc++;

    uint64_t *pml4_virt = NULL;
    uint64_t pml4_phys = 0;
    uint64_t entry = 0;
    uint64_t user_rsp = 0;
    uint64_t brk_end = 0;
    int rc = elf64_load_image(node->data, node->size, argv, argc, envp, envc,
                              &pml4_virt, &pml4_phys, &entry, &user_rsp, &brk_end);
    if (rc != 0) {
        return rc;
    }

    int slot = 1;
    uint64_t kbase = 0;
    uint64_t ktop = 0;
    if (alloc_kstack_for_slot(slot, &kbase, &ktop) != 0) {
        vmm_destroy_user_pml4(pml4_virt, pml4_phys);
        return -12;
    }

    memset(&procs[slot], 0, sizeof(procs[slot]));
    procs[slot].pid = next_pid++;
    procs[slot].ppid = 0;
    procs[slot].state = PROC_RUNNING;
    procs[slot].kstack_base = kbase;
    procs[slot].kstack_top = ktop;
    procs[slot].pml4_virt = pml4_virt;
    procs[slot].pml4_phys = pml4_phys;
    procs[slot].brk_start = brk_end;
    procs[slot].brk_curr = brk_end;
    procs[slot].mmap_curr = USER_MMAP_BASE;
    procs[slot].uid = 0;
    procs[slot].gid = 0;
    procs[slot].caps = 0xFFFFFFFFU;
    strcpy(procs[slot].cwd, "/root");
    strncpy(procs[slot].name, path_basename(path), sizeof(procs[slot].name) - 1);
    vfs_init_stdio_fds(procs[slot].fd_table);

    procs[0].pml4_virt = vmm_get_kernel_pml4();
    procs[0].pml4_phys = vmm_get_kernel_pml4_phys();
    procs[0].state = PROC_READY;

    current_idx = slot;
    tss_set_rsp0(ktop);
    vmm_switch_pml4(pml4_phys);
    enter_ring3(entry, user_rsp);
}

int64_t proc_fork(struct syscall_regs *parent_regs) {
    struct process *parent = proc_current();
    if (!parent || !parent_regs) {
        return -22;
    }

    int slot = -1;
    for (size_t i = 1; i < MAX_PROCS; i++) {
        if (procs[i].state == PROC_UNUSED) {
            slot = (int)i;
            break;
        }
    }
    if (slot < 0) {
        return -11;
    }

    uint64_t kbase = 0;
    uint64_t ktop = 0;
    if (alloc_kstack_for_slot(slot, &kbase, &ktop) != 0) {
        return -12;
    }

    uint64_t child_pml4_phys = 0;
    uint64_t *child_pml4_virt = vmm_clone_user_pml4(parent->pml4_virt, &child_pml4_phys);
    if (!child_pml4_virt) {
        return -12;
    }

    struct process *child = &procs[slot];
    memset(child, 0, sizeof(*child));
    child->pid = next_pid++;
    child->ppid = parent->pid;
    child->state = PROC_READY;
    child->kstack_base = kbase;
    child->kstack_top = ktop;
    child->pml4_virt = child_pml4_virt;
    child->pml4_phys = child_pml4_phys;
    child->brk_start = parent->brk_start;
    child->brk_curr = parent->brk_curr;
    child->mmap_curr = parent->mmap_curr;
    child->uid = parent->uid;
    child->gid = parent->gid;
    child->caps = parent->caps;
    strcpy(child->cwd, parent->cwd);
    strcpy(child->name, parent->name);
    vfs_clone_fds(child->fd_table, parent->fd_table);

    uint64_t sp = ktop;
    sp -= sizeof(struct syscall_regs);
    struct syscall_regs *cregs = (struct syscall_regs *)(uintptr_t)sp;
    memcpy(cregs, parent_regs, sizeof(struct syscall_regs));
    cregs->rax = 0;

    sp -= sizeof(uint64_t);
    *(uint64_t *)(uintptr_t)sp = (uint64_t)(uintptr_t)fork_return_trampoline;
    for (int i = 0; i < 6; i++) {
        sp -= sizeof(uint64_t);
        *(uint64_t *)(uintptr_t)sp = 0;
    }
    child->rsp = sp;

    return (int64_t)child->pid;
}

static void free_str_list(char **list, int count) {
    if (!list) return;
    for (int i = 0; i < count; i++) {
        if (list[i]) kfree(list[i]);
    }
    kfree(list);
}

static int copy_user_str_array(uint64_t *pml4, char *const user_arr[], char ***out_arr, int *out_cnt) {
    char **arr = (char **)kmalloc(sizeof(char *) * 65U);
    if (!arr) return -12;
    memset(arr, 0, sizeof(char *) * 65U);
    int cnt = 0;

    if (user_arr) {
        while (cnt < 64) {
            if (!vmm_is_user_range_mapped(pml4, (uint64_t)(uintptr_t)&user_arr[cnt], sizeof(char *), 0)) {
                free_str_list(arr, cnt);
                return -14;
            }
            const char *uptr = user_arr[cnt];
            if (!uptr) {
                break;
            }
            if (!vmm_is_user_range_mapped(pml4, (uint64_t)(uintptr_t)uptr, 1, 0)) {
                free_str_list(arr, cnt);
                return -14;
            }
            size_t len = 0;
            while (len < 1024 && vmm_is_user_range_mapped(pml4, (uint64_t)(uintptr_t)(uptr + len), 1, 0)) {
                if (uptr[len] == '\0') break;
                len++;
            }
            char *copy = (char *)kmalloc(len + 1);
            if (!copy) {
                free_str_list(arr, cnt);
                return -12;
            }
            memcpy(copy, uptr, len);
            copy[len] = '\0';
            arr[cnt++] = copy;
        }
    }
    *out_arr = arr;
    *out_cnt = cnt;
    return 0;
}

int64_t proc_execve(struct syscall_regs *regs, const char *path, char *const argv[], char *const envp[]) {
    struct process *cur = proc_current();
    if (!cur || !regs || !path) {
        return -22;
    }

    struct vfs_node *node = vfs_lookup_at(cur->cwd, path, 1);
    if (!node || node->type != VFS_FILE || !node->data) {
        return -2;
    }

    char **kargv = NULL;
    char **kenvp = NULL;
    int argc = 0;
    int envc = 0;
    int rc = copy_user_str_array(cur->pml4_virt, argv, &kargv, &argc);
    if (rc != 0) return rc;
    rc = copy_user_str_array(cur->pml4_virt, envp, &kenvp, &envc);
    if (rc != 0) {
        free_str_list(kargv, argc);
        return rc;
    }

    char name_buf[64];
    strncpy(name_buf, path_basename(path), sizeof(name_buf) - 1);
    name_buf[sizeof(name_buf) - 1] = '\0';

    uint64_t *new_pml4_virt = NULL;
    uint64_t new_pml4_phys = 0;
    uint64_t entry = 0;
    uint64_t user_rsp = 0;
    uint64_t brk_end = 0;

    rc = elf64_load_image(node->data, node->size, kargv, argc, kenvp, envc,
                          &new_pml4_virt, &new_pml4_phys, &entry, &user_rsp, &brk_end);
    free_str_list(kargv, argc);
    free_str_list(kenvp, envc);
    if (rc != 0) {
        return rc;
    }

    uint64_t *old_pml4_virt = cur->pml4_virt;
    uint64_t old_pml4_phys = cur->pml4_phys;

    cur->pml4_virt = new_pml4_virt;
    cur->pml4_phys = new_pml4_phys;
    cur->brk_start = brk_end;
    cur->brk_curr = brk_end;
    cur->mmap_curr = USER_MMAP_BASE;
    strcpy(cur->name, name_buf);

    vmm_switch_pml4(new_pml4_phys);
    if (old_pml4_virt && old_pml4_phys != vmm_get_kernel_pml4_phys()) {
        vmm_destroy_user_pml4(old_pml4_virt, old_pml4_phys);
    }

    regs->rax = 0;
    regs->rdi = (uint64_t)argc;
    regs->rsi = user_rsp + 8ULL;
    regs->rdx = user_rsp + 8ULL + ((uint64_t)argc + 1ULL) * 8ULL;
    regs->rcx = entry;
    regs->r11 = 0x202ULL;
    regs->rip = entry;
    regs->rflags = 0x202ULL;
    regs->user_rsp = user_rsp;
    regs->cs = 0x23ULL;
    regs->ss = 0x1BULL;

    return 0;
}

int64_t proc_waitpid(int32_t pid, int32_t *status_out, int options) {
    struct process *cur = proc_current();
    if (!cur) {
        return -10;
    }

    for (;;) {
        int found_child = 0;
        for (size_t i = 1; i < MAX_PROCS; i++) {
            if (procs[i].state == PROC_UNUSED || procs[i].ppid != cur->pid) {
                continue;
            }
            if (pid > 0 && procs[i].pid != (uint32_t)pid) {
                continue;
            }
            found_child = 1;
            if (procs[i].state == PROC_ZOMBIE) {
                uint32_t cpid = procs[i].pid;
                if (status_out) {
                    *status_out = (procs[i].exit_status & 0xFF) << 8;
                }
                procs[i].state = PROC_UNUSED;
                procs[i].pid = 0;
                procs[i].ppid = 0;
                return (int64_t)cpid;
            }
        }
        if (!found_child) {
            return -10;
        }
        if (options & 1) {
            return 0;
        }
        sched_yield();
    }
}

void proc_exit(int status) {
    struct process *cur = proc_current();
    if (!cur || cur->pid == 0) {
        for (;;) {
            __asm__ volatile ("cli; hlt");
        }
    }

    vfs_close_all_fds(cur->fd_table);

    for (size_t i = 1; i < MAX_PROCS; i++) {
        if (procs[i].state != PROC_UNUSED && procs[i].ppid == cur->pid) {
            procs[i].ppid = 1;
        }
    }

    uint64_t *old_virt = cur->pml4_virt;
    uint64_t old_phys = cur->pml4_phys;
    cur->pml4_virt = vmm_get_kernel_pml4();
    cur->pml4_phys = vmm_get_kernel_pml4_phys();
    vmm_switch_pml4(cur->pml4_phys);
    if (old_virt && old_phys != vmm_get_kernel_pml4_phys()) {
        vmm_destroy_user_pml4(old_virt, old_phys);
    }

    cur->exit_status = status;
    cur->state = PROC_ZOMBIE;

    sched_yield();
    for (;;) {
        __asm__ volatile ("sti; hlt");
        sched_yield();
    }
}

int proc_kill(int32_t pid, int sig) {
    struct process *cur = proc_current();
    if (pid <= 1) {
        return -1;
    }
    for (size_t i = 1; i < MAX_PROCS; i++) {
        if (procs[i].state != PROC_UNUSED && procs[i].state != PROC_ZOMBIE && procs[i].pid == (uint32_t)pid) {
            if (cur && cur->uid != 0 && cur->uid != procs[i].uid) {
                return -1;
            }
            if (sig == 0) {
                return 0;
            }
            if (sig == 9 || sig == 15 || sig == 2) {
                if (&procs[i] == cur) {
                    proc_exit(128 + sig);
                }
                vfs_close_all_fds(procs[i].fd_table);
                if (procs[i].pml4_virt && procs[i].pml4_phys != vmm_get_kernel_pml4_phys()) {
                    vmm_destroy_user_pml4(procs[i].pml4_virt, procs[i].pml4_phys);
                }
                procs[i].pml4_virt = NULL;
                procs[i].pml4_phys = 0;
                procs[i].exit_status = 128 + sig;
                procs[i].state = PROC_ZOMBIE;
                return 0;
            }
            procs[i].pending_sig |= (1U << (sig & 31));
            return 0;
        }
    }
    return -3;
}

uint64_t proc_brk(uint64_t addr) {
    struct process *cur = proc_current();
    if (!cur || !cur->pml4_virt) {
        return 0;
    }
    if (addr == 0 || addr < cur->brk_start || addr >= 0x0000700000000000ULL) {
        return cur->brk_curr;
    }
    uint64_t old_end = (cur->brk_curr + PAGE_SIZE - 1ULL) & ~(PAGE_SIZE - 1ULL);
    uint64_t new_end = (addr + PAGE_SIZE - 1ULL) & ~(PAGE_SIZE - 1ULL);

    if (new_end > old_end) {
        for (uint64_t va = old_end; va < new_end; va += PAGE_SIZE) {
            uint64_t phys = pmm_alloc_zero_page();
            if (phys == 0 || vmm_map_page(cur->pml4_virt, va, phys, PTE_USER | PTE_RW | PTE_NO_EXEC) != 0) {
                if (phys) pmm_free_page(phys);
                return cur->brk_curr;
            }
        }
    } else if (new_end < old_end) {
        for (uint64_t va = new_end; va < old_end; va += PAGE_SIZE) {
            uint64_t phys = vmm_virt_to_phys(cur->pml4_virt, va);
            if (phys) {
                vmm_unmap_page(cur->pml4_virt, va);
                pmm_free_page(phys);
            }
        }
    }
    cur->brk_curr = addr;
    return cur->brk_curr;
}

uint64_t proc_mmap(uint64_t addr, size_t len, uint64_t prot, uint64_t flags) {
    (void)flags;
    struct process *cur = proc_current();
    if (!cur || !cur->pml4_virt || len == 0) {
        return (uint64_t)-22;
    }
    size_t pages = (len + PAGE_SIZE - 1ULL) / PAGE_SIZE;
    uint64_t base = addr ? (addr & ~(PAGE_SIZE - 1ULL)) : cur->mmap_curr;
    if (base == 0 || base + pages * PAGE_SIZE >= 0x0000700000000000ULL) {
        return (uint64_t)-12;
    }
    uint64_t pflags = PTE_USER;
    if (prot & 2ULL) pflags |= PTE_RW;
    if (!(prot & 4ULL)) pflags |= PTE_NO_EXEC;

    for (size_t i = 0; i < pages; i++) {
        uint64_t va = base + i * PAGE_SIZE;
        uint64_t phys = pmm_alloc_zero_page();
        if (phys == 0 || vmm_map_page(cur->pml4_virt, va, phys, pflags) != 0) {
            if (phys) pmm_free_page(phys);
            return (uint64_t)-12;
        }
    }
    if (!addr) {
        cur->mmap_curr = base + pages * PAGE_SIZE;
    }
    return base;
}

int proc_munmap(uint64_t addr, size_t len) {
    struct process *cur = proc_current();
    if (!cur || !cur->pml4_virt || (addr & (PAGE_SIZE - 1ULL)) != 0 || len == 0) {
        return -22;
    }
    size_t pages = (len + PAGE_SIZE - 1ULL) / PAGE_SIZE;
    for (size_t i = 0; i < pages; i++) {
        uint64_t va = addr + i * PAGE_SIZE;
        uint64_t phys = vmm_virt_to_phys(cur->pml4_virt, va);
        if (phys) {
            vmm_unmap_page(cur->pml4_virt, va);
            pmm_free_page(phys);
        }
    }
    return 0;
}

int proc_chdir(const char *path) {
    struct process *cur = proc_current();
    if (!cur || !path) {
        return -22;
    }
    char abs[VFS_MAX_PATH];
    if (vfs_resolve_path(cur->cwd, path, abs, sizeof(abs)) != 0) {
        return -22;
    }
    struct vfs_node *node = vfs_lookup_at("/", abs, 1);
    if (!node) {
        return -2;
    }
    if (node->type != VFS_DIR) {
        return -20;
    }
    strcpy(cur->cwd, abs);
    return 0;
}

int proc_getcwd(char *buf, size_t size) {
    struct process *cur = proc_current();
    const char *cwd = cur ? cur->cwd : "/";
    size_t len = strlen(cwd) + 1;
    if (!buf || size < len) {
        return -34;
    }
    memcpy(buf, cwd, len);
    return (int)len;
}

int proc_getprocs(struct proc_info *out, size_t max_count) {
    if (!out || max_count == 0) {
        return 0;
    }
    size_t n = 0;
    for (size_t i = 1; i < MAX_PROCS && n < max_count; i++) {
        if (procs[i].state != PROC_UNUSED) {
            out[n].pid = procs[i].pid;
            out[n].ppid = procs[i].ppid;
            out[n].uid = procs[i].uid;
            out[n].state = (uint32_t)procs[i].state;
            strcpy(out[n].name, procs[i].name);
            n++;
        }
    }
    return (int)n;
}
