.intel_syntax noprefix
.code64

.section .text

.global outb
outb:
    mov dx, di
    mov al, sil
    out dx, al
    ret

.global outw
outw:
    mov dx, di
    mov ax, si
    out dx, ax
    ret

.global inb
inb:
    mov dx, di
    xor eax, eax
    in al, dx
    ret

.global inw
inw:
    mov dx, di
    xor eax, eax
    in ax, dx
    ret

.global cpu_cli
cpu_cli:
    cli
    ret

.global cpu_hlt
cpu_hlt:
    hlt
    ret

.global cpu_halt_forever
cpu_halt_forever:
    cli
1:
    hlt
    jmp 1b

.global cpu_triple_fault
cpu_triple_fault:
    cli
    lidt [rip + null_idt]
    int3
    jmp cpu_halt_forever

.section .rodata
.align 8
null_idt:
    .word 0
    .quad 0
