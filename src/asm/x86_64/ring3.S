.section .text
.global enter_ring3
.type enter_ring3, @function

enter_ring3:
    cli
    mov $0x1B, %ax
    mov %ax, %ds
    mov %ax, %es
    mov %ax, %fs
    swapgs
    pushq $0x1B
    pushq %rsi
    pushfq
    popq %rax
    orq $0x200, %rax
    pushq %rax
    pushq $0x23
    pushq %rdi
    iretq
