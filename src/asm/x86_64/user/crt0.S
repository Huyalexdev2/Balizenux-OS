.section .text
.global _start
.extern main
.extern exit
.extern __libc_init_environ

_start:
    mov (%rsp), %rdi
    lea 8(%rsp), %rsi
    lea 16(%rsp,%rdi,8), %rdx
    push %rdi
    push %rsi
    push %rdx
    mov %rdx, %rdi
    call __libc_init_environ
    pop %rdx
    pop %rsi
    pop %rdi
    call main
    mov %eax, %edi
    call exit
