.section .text
.global syscall_entry
.type syscall_entry, @function
.extern syscall_dispatch

syscall_entry:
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
