#include "elf.h"
#include "pmm.h"
#include "vmm.h"
#include "string.h"

#define USER_LIMIT       0x0000800000000000ULL
#define USER_STACK_TOP   0x00007FFFFFFFE000ULL
#define USER_STACK_PAGES 64U

int elf64_validate(const uint8_t *data, size_t size) {
    if (!data || size < sizeof(struct elf64_ehdr)) {
        return -8;
    }
    const struct elf64_ehdr *eh = (const struct elf64_ehdr *)data;
    if (eh->e_ident[0] != ELF_MAGIC0 || eh->e_ident[1] != ELF_MAGIC1 ||
        eh->e_ident[2] != ELF_MAGIC2 || eh->e_ident[3] != ELF_MAGIC3) {
        return -8;
    }
    if (eh->e_ident[4] != ELFCLASS64 || eh->e_ident[5] != ELFDATA2LSB) {
        return -8;
    }
    if (eh->e_type != ET_EXEC || eh->e_machine != EM_X86_64) {
        return -8;
    }
    if (eh->e_phoff + (uint64_t)eh->e_phnum * sizeof(struct elf64_phdr) > size) {
        return -8;
    }
    if (eh->e_entry == 0 || eh->e_entry >= USER_LIMIT) {
        return -8;
    }
    return 0;
}

static int copy_to_user_pml4(uint64_t *pml4, uint64_t uaddr, const void *src, size_t len) {
    uint64_t hhdm = vmm_get_hhdm();
    const uint8_t *in = (const uint8_t *)src;
    size_t done = 0;
    while (done < len) {
        uint64_t va = uaddr + done;
        uint64_t phys = vmm_virt_to_phys(pml4, va);
        if (phys == 0) {
            return -14;
        }
        size_t page_off = (size_t)(va & (PAGE_SIZE - 1ULL));
        size_t chunk = PAGE_SIZE - page_off;
        if (chunk > len - done) {
            chunk = len - done;
        }
        uint8_t *dst = (uint8_t *)(uintptr_t)(phys + hhdm);
        memcpy(dst, in + done, chunk);
        done += chunk;
    }
    return 0;
}

static int zero_user_pml4(uint64_t *pml4, uint64_t uaddr, size_t len) {
    uint64_t hhdm = vmm_get_hhdm();
    size_t done = 0;
    while (done < len) {
        uint64_t va = uaddr + done;
        uint64_t phys = vmm_virt_to_phys(pml4, va);
        if (phys == 0) {
            return -14;
        }
        size_t page_off = (size_t)(va & (PAGE_SIZE - 1ULL));
        size_t chunk = PAGE_SIZE - page_off;
        if (chunk > len - done) {
            chunk = len - done;
        }
        uint8_t *dst = (uint8_t *)(uintptr_t)(phys + hhdm);
        memset(dst, 0, chunk);
        done += chunk;
    }
    return 0;
}

int elf64_load_image(const uint8_t *data, size_t size,
                     char *const argv[], int argc,
                     char *const envp[], int envc,
                     uint64_t **out_pml4_virt, uint64_t *out_pml4_phys,
                     uint64_t *out_entry, uint64_t *out_user_rsp,
                     uint64_t *out_brk) {
    int rc = elf64_validate(data, size);
    if (rc != 0) {
        return rc;
    }

    uint64_t pml4_phys = 0;
    uint64_t *pml4_virt = vmm_create_user_pml4(&pml4_phys);
    if (!pml4_virt) {
        return -12;
    }

    const struct elf64_ehdr *eh = (const struct elf64_ehdr *)data;
    const struct elf64_phdr *ph = (const struct elf64_phdr *)(data + eh->e_phoff);
    uint64_t max_vaddr = 0x00400000ULL;

    for (uint16_t i = 0; i < eh->e_phnum; i++) {
        if (ph[i].p_type != PT_LOAD || ph[i].p_memsz == 0) {
            continue;
        }
        if (ph[i].p_vaddr >= USER_LIMIT || ph[i].p_memsz >= USER_LIMIT ||
            ph[i].p_vaddr + ph[i].p_memsz >= USER_LIMIT) {
            vmm_destroy_user_pml4(pml4_virt, pml4_phys);
            return -8;
        }
        if (ph[i].p_filesz > ph[i].p_memsz || ph[i].p_offset + ph[i].p_filesz > size) {
            vmm_destroy_user_pml4(pml4_virt, pml4_phys);
            return -8;
        }

        uint64_t seg_start = ph[i].p_vaddr & ~(PAGE_SIZE - 1ULL);
        uint64_t seg_end = (ph[i].p_vaddr + ph[i].p_memsz + PAGE_SIZE - 1ULL) & ~(PAGE_SIZE - 1ULL);
        uint64_t flags = PTE_USER | PTE_RW;
        if (!(ph[i].p_flags & PF_X)) {
            flags |= PTE_NO_EXEC;
        }

        for (uint64_t va = seg_start; va < seg_end; va += PAGE_SIZE) {
            uint64_t existing_pte = 0;
            if (!vmm_get_pte(pml4_virt, va, &existing_pte)) {
                uint64_t phys = pmm_alloc_zero_page();
                if (phys == 0 || vmm_map_page(pml4_virt, va, phys, flags) != 0) {
                    if (phys != 0) pmm_free_page(phys);
                    vmm_destroy_user_pml4(pml4_virt, pml4_phys);
                    return -12;
                }
            } else {
                uint64_t new_flags = (existing_pte & ~PTE_ADDR_MASK) | PTE_USER;
                if (ph[i].p_flags & PF_W) new_flags |= PTE_RW;
                if (ph[i].p_flags & PF_X) new_flags &= ~PTE_NO_EXEC;
                vmm_map_page(pml4_virt, va, existing_pte & PTE_ADDR_MASK, new_flags);
            }
        }

        if (ph[i].p_filesz > 0) {
            if (copy_to_user_pml4(pml4_virt, ph[i].p_vaddr, data + ph[i].p_offset, (size_t)ph[i].p_filesz) != 0) {
                vmm_destroy_user_pml4(pml4_virt, pml4_phys);
                return -14;
            }
        }
        if (ph[i].p_memsz > ph[i].p_filesz) {
            if (zero_user_pml4(pml4_virt, ph[i].p_vaddr + ph[i].p_filesz,
                               (size_t)(ph[i].p_memsz - ph[i].p_filesz)) != 0) {
                vmm_destroy_user_pml4(pml4_virt, pml4_phys);
                return -14;
            }
        }

        if (seg_end > max_vaddr) {
            max_vaddr = seg_end;
        }
    }

    uint64_t stack_bottom = USER_STACK_TOP - (USER_STACK_PAGES * PAGE_SIZE);
    for (uint64_t va = stack_bottom; va < USER_STACK_TOP; va += PAGE_SIZE) {
        uint64_t phys = pmm_alloc_zero_page();
        if (phys == 0 || vmm_map_page(pml4_virt, va, phys, PTE_USER | PTE_RW | PTE_NO_EXEC) != 0) {
            if (phys != 0) pmm_free_page(phys);
            vmm_destroy_user_pml4(pml4_virt, pml4_phys);
            return -12;
        }
    }

    uint64_t sp = USER_STACK_TOP;
    uint64_t arg_ptrs[65];
    uint64_t env_ptrs[65];
    if (argc > 64) argc = 64;
    if (envc > 64) envc = 64;

    for (int i = envc - 1; i >= 0; i--) {
        size_t len = strlen(envp[i]) + 1;
        sp -= len;
        copy_to_user_pml4(pml4_virt, sp, envp[i], len);
        env_ptrs[i] = sp;
    }
    for (int i = argc - 1; i >= 0; i--) {
        size_t len = strlen(argv[i]) + 1;
        sp -= len;
        copy_to_user_pml4(pml4_virt, sp, argv[i], len);
        arg_ptrs[i] = sp;
    }

    sp &= ~0xFULL;
    size_t ptr_slots = 1 + (size_t)argc + 1 + (size_t)envc + 1;
    if (ptr_slots & 1U) {
        sp -= 8;
    }

    uint64_t zero = 0;
    sp -= 8;
    copy_to_user_pml4(pml4_virt, sp, &zero, 8);
    for (int i = envc - 1; i >= 0; i--) {
        sp -= 8;
        copy_to_user_pml4(pml4_virt, sp, &env_ptrs[i], 8);
    }
    sp -= 8;
    copy_to_user_pml4(pml4_virt, sp, &zero, 8);
    for (int i = argc - 1; i >= 0; i--) {
        sp -= 8;
        copy_to_user_pml4(pml4_virt, sp, &arg_ptrs[i], 8);
    }
    uint64_t argc64 = (uint64_t)argc;
    sp -= 8;
    copy_to_user_pml4(pml4_virt, sp, &argc64, 8);

    *out_pml4_virt = pml4_virt;
    *out_pml4_phys = pml4_phys;
    *out_entry = eh->e_entry;
    *out_user_rsp = sp;
    *out_brk = max_vaddr;
    return 0;
}
