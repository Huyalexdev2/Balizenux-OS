[bits 32]
section .text.entry

global stage2_entry
extern stage2_main
extern __bss_start
extern __bss_end

stage2_entry:
    jmp stage2_pm_start
    times 8 - ($ - stage2_entry) db 0x90

global stage2_hdr
stage2_hdr:
    dd 0x425A5332
    dd 0
    dd 0
    dd 0
    dd 0
    dd 0

stage2_pm_start:
    cli
    mov ax, 0x10
    mov ds, ax
    mov es, ax
    mov fs, ax
    mov gs, ax
    mov ss, ax
    mov esp, 0x70000

    mov edi, __bss_start
    mov ecx, __bss_end
    sub ecx, edi
    xor eax, eax
    rep stosb

    call stage2_main
    
.hang:
    cli
    hlt
    jmp .hang

global bios_read_sectors_rm
bios_read_sectors_rm:
    push ebp
    mov ebp, esp
    push ebx
    push esi
    push edi

    mov eax, [ebp + 8]
    mov [rm_dap_lba_lo], eax
    mov dword [rm_dap_lba_hi], 0
    mov eax, [ebp + 12]
    mov [rm_dap_count], ax
    mov eax, [ebp + 16]
    mov [rm_dap_off], ax
    shr eax, 16
    shl eax, 12
    mov [rm_dap_seg], ax

    mov [saved_esp], esp
    lgdt [gdt_all_desc]
    jmp 0x18:.pm16

[bits 16]
.pm16:
    mov ax, 0x20
    mov ds, ax
    mov es, ax
    mov ss, ax
    mov eax, cr0
    and eax, 0xFFFFFFFE
    mov cr0, eax
    jmp 0x0000:.rm16

.rm16:
    xor ax, ax
    mov ds, ax
    mov es, ax
    mov ss, ax
    mov sp, 0x6000
    lidt [rm_idt]
    sti

    mov si, rm_dap
    mov ah, 0x42
    mov dl, [0x5004]
    int 0x13
    jc .rm_fail
    xor ax, ax
    jmp .rm_done
.rm_fail:
    mov ax, 1
.rm_done:
    cli
    mov [rm_status], ax
    lgdt [gdt_all_desc]
    mov eax, cr0
    or eax, 1
    mov cr0, eax
    jmp 0x08:.pm32

[bits 32]
.pm32:
    mov ax, 0x10
    mov ds, ax
    mov es, ax
    mov fs, ax
    mov gs, ax
    mov ss, ax
    mov esp, [saved_esp]
    movzx eax, word [rm_status]

    pop edi
    pop esi
    pop ebx
    pop ebp
    ret

global stage2_enter_long_mode
stage2_enter_long_mode:
    mov eax, [esp + 4]
    mov ebx, [esp + 8]
    mov ecx, [esp + 12]
    mov edx, [esp + 16]
    mov esi, [esp + 20]
    mov edi, [esp + 24]

    mov [lm_entry_lo], eax
    mov [lm_entry_hi], ebx
    mov [lm_pml4], ecx
    mov [lm_binfo_lo], esi
    mov [lm_binfo_hi], edi
    mov [lm_pml4_hi], edx

    cli
    mov eax, cr4
    or eax, (1 << 5)
    mov cr4, eax

    mov eax, [lm_pml4]
    mov cr3, eax

    mov ecx, 0xC0000080
    rdmsr
    or eax, (1 << 8) | (1 << 11)
    wrmsr

    mov eax, cr0
    or eax, (1 << 31) | (1 << 16)
    mov cr0, eax

    lgdt [gdt64_desc]
    jmp 0x08:long_mode_stub

[bits 64]
long_mode_stub:
    mov ax, 0x10
    mov ds, ax
    mov es, ax
    mov fs, ax
    mov gs, ax
    mov ss, ax

    mov rsp, 0x0000000000070000
    mov rdi, [rel lm_binfo_lo]
    mov rax, [rel lm_entry_lo]
    jmp rax

[bits 32]
section .data
align 8
saved_esp: dd 0
rm_status: dw 0

rm_idt:
    dw 0x03FF
    dd 0

align 4
rm_dap:
    db 16
    db 0
rm_dap_count:  dw 0
rm_dap_off:    dw 0
rm_dap_seg:    dw 0
rm_dap_lba_lo: dd 0
rm_dap_lba_hi: dd 0

align 8
lm_entry_lo: dd 0
lm_entry_hi: dd 0
lm_binfo_lo: dd 0
lm_binfo_hi: dd 0
lm_pml4:     dd 0
lm_pml4_hi:  dd 0

align 8
gdt_all_start:
    dq 0x0000000000000000
    dq 0x00CF9A000000FFFF
    dq 0x00CF92000000FFFF
    dq 0x00009A000000FFFF
    dq 0x000092000000FFFF
gdt_all_end:

gdt_all_desc:
    dw gdt_all_end - gdt_all_start - 1
    dd gdt_all_start

align 8
gdt64_start:
    dq 0x0000000000000000
    dq 0x00209A0000000000
    dq 0x0000920000000000
gdt64_end:

gdt64_desc:
    dw gdt64_end - gdt64_start - 1
    dq gdt64_start