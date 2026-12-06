.section .text

.global abi_inb
.type abi_inb, @function
abi_inb:
    mov %di, %dx
    xor %eax, %eax
    inb %dx, %al
    ret

.global abi_inw
.type abi_inw, @function
abi_inw:
    mov %di, %dx
    xor %eax, %eax
    inw %dx, %ax
    ret

.global abi_inl
.type abi_inl, @function
abi_inl:
    mov %di, %dx
    inl %dx, %eax
    ret

.global abi_outb
.type abi_outb, @function
abi_outb:
    mov %di, %dx
    mov %sil, %al
    outb %al, %dx
    ret

.global abi_outw
.type abi_outw, @function
abi_outw:
    mov %di, %dx
    mov %si, %ax
    outw %ax, %dx
    ret

.global abi_outl
.type abi_outl, @function
abi_outl:
    mov %di, %dx
    mov %esi, %eax
    outl %eax, %dx
    ret

.global abi_io_wait
.type abi_io_wait, @function
abi_io_wait:
    mov $0x80, %dx
    xor %eax, %eax
    outb %al, %dx
    ret

.global abi_rdmsr
.type abi_rdmsr, @function
abi_rdmsr:
    mov %edi, %ecx
    rdmsr
    shlq $32, %rdx
    orq %rdx, %rax
    ret

.global abi_wrmsr
.type abi_wrmsr, @function
abi_wrmsr:
    mov %edi, %ecx
    mov %rsi, %rax
    mov %rsi, %rdx
    shrq $32, %rdx
    wrmsr
    ret

.global abi_read_cr0
.type abi_read_cr0, @function
abi_read_cr0:
    mov %cr0, %rax
    ret

.global abi_write_cr0
.type abi_write_cr0, @function
abi_write_cr0:
    mov %rdi, %cr0
    ret

.global abi_read_cr2
.type abi_read_cr2, @function
abi_read_cr2:
    mov %cr2, %rax
    ret

.global abi_read_cr3
.type abi_read_cr3, @function
abi_read_cr3:
    mov %cr3, %rax
    ret

.global abi_write_cr3
.type abi_write_cr3, @function
abi_write_cr3:
    mov %rdi, %cr3
    ret

.global abi_read_cr4
.type abi_read_cr4, @function
abi_read_cr4:
    mov %cr4, %rax
    ret

.global abi_write_cr4
.type abi_write_cr4, @function
abi_write_cr4:
    mov %rdi, %cr4
    ret

.global abi_read_rflags
.type abi_read_rflags, @function
abi_read_rflags:
    pushfq
    pop %rax
    ret

.global abi_cli
.type abi_cli, @function
abi_cli:
    cli
    ret

.global abi_sti
.type abi_sti, @function
abi_sti:
    sti
    ret

.global abi_hlt
.type abi_hlt, @function
abi_hlt:
    hlt
    ret

.global abi_invlpg
.type abi_invlpg, @function
abi_invlpg:
    invlpg (%rdi)
    ret

.global abi_context_switch
.type abi_context_switch, @function
abi_context_switch:
    push %rbp
    push %rbx
    push %r12
    push %r13
    push %r14
    push %r15

    mov %rsp, (%rdi)
    mov %rsi, %rsp

    pop %r15
    pop %r14
    pop %r13
    pop %r12
    pop %rbx
    pop %rbp

    ret

.extern syscall_dispatch
.global abi_syscall_raw_entry
.type abi_syscall_raw_entry, @function
abi_syscall_raw_entry:
    push %rax
    push %rdi
    push %rsi
    push %rdx
    push %rcx
    push %r11
    push %rbx
    push %rbp
    push %r12
    push %r13
    push %r14
    push %r15

    mov %rsp, %rdi
    call syscall_dispatch
    mov %rax, 88(%rsp)

    pop %r15
    pop %r14
    pop %r13
    pop %r12
    pop %rbp
    pop %rbx
    pop %r11
    pop %rcx
    pop %rdx
    pop %rsi
    pop %rdi
    pop %rax

    sysretq
