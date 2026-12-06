.section .text
.global _start
.extern os_main

_start:
    cli
    cld
    lea boot_stack_top(%rip), %rsp
    and $-16, %rsp
    call os_main
1:
    cli
    hlt
    jmp 1b

.section .bss
.align 16
boot_stack_bottom:
    .skip 32768
boot_stack_top:
