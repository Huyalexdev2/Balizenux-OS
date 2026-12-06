.section .text
.global syscall_entry
.type syscall_entry, @function
.extern syscall_dispatch

syscall_entry:
    swapgs
    mov %rsp, %gs:8
    mov %gs:0, %rsp

    pushq $0x1B
    pushq %gs:8
    pushq %r11
    pushq $0x23
    pushq %rcx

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
    push %r8
    push %r9
    push %r10

    sti
    mov %rsp, %rdi
    call syscall_dispatch
    mov %rax, 112(%rsp)
    cli

    pop %r10
    pop %r9
    pop %r8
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

    pop %rcx
    add $8, %rsp
    pop %r11
    orq $0x200, %r11
    popq %gs:8
    add $8, %rsp
    mov %gs:8, %rsp
    swapgs
    sysretq

.global fork_return_trampoline
.type fork_return_trampoline, @function
fork_return_trampoline:
    cli
    pop %r10
    pop %r9
    pop %r8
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

    mov $0x1B, %dx
    mov %dx, %ds
    mov %dx, %es
    mov %dx, %fs
    swapgs
    iretq
