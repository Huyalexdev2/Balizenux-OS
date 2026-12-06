[bits 16]
[org 0x7C00]

start:
    cli
    xor ax, ax
    mov ds, ax
    mov es, ax
    mov ss, ax
    mov sp, 0x7000
    jmp 0x0000:main16

main16:
    movzx eax, dl
    mov [0x5004], eax

    call enable_a20
    call query_e820
    call load_stage2

    cli
    lgdt [gdt32_desc]
    mov eax, cr0
    or eax, 1
    mov cr0, eax
    jmp 0x08:pm32_trampoline

enable_a20:
    mov ax, 0x2401
    int 0x15
    in al, 0x92
    test al, 2
    jnz .done
    or al, 2
    and al, 0xFE
    out 0x92, al
.done:
    ret

query_e820:
    xor ebx, ebx
    mov di, 0x5010
    xor bp, bp
.loop:
    mov eax, 0xE820
    mov edx, 0x534D4150
    mov ecx, 24
    mov dword [es:di + 20], 1
    int 0x15
    jc .done
    cmp eax, 0x534D4150
    jne .done
    test ecx, ecx
    jz .skip
    cmp dword [es:di + 8], 0
    jne .keep
    cmp dword [es:di + 12], 0
    je .skip
.keep:
    add di, 24
    inc bp
    cmp bp, 128
    jae .done
.skip:
    test ebx, ebx
    jnz .loop
.done:
    mov [0x5000], bp
    mov word [0x5002], 0
    ret

load_stage2:
    mov ah, 0x41
    mov bx, 0x55AA
    mov dl, [0x5004]
    int 0x13
    jc .chs_fallback

    mov word [dap_count], 32
    mov word [dap_off], 0x8000
    mov word [dap_seg], 0x0000
    mov dword [dap_lba_lo], 1
    mov dword [dap_lba_hi], 0
    mov si, dap_packet
    mov ah, 0x42
    mov dl, [0x5004]
    int 0x13
    jc .disk_err

    mov word [dap_count], 32
    mov word [dap_off], 0xC000
    mov word [dap_seg], 0x0000
    mov dword [dap_lba_lo], 33
    mov dword [dap_lba_hi], 0
    mov si, dap_packet
    mov ah, 0x42
    mov dl, [0x5004]
    int 0x13
    jc .disk_err
    ret

.chs_fallback:
    mov ax, 0x0220
    mov cx, 0x0002
    mov dh, 0
    mov dl, [0x5004]
    mov bx, 0x8000
    int 0x13
    jc .disk_err

    mov ax, 0x0220
    mov cx, 0x0022
    mov dh, 0
    mov dl, [0x5004]
    mov bx, 0xC000
    int 0x13
    jc .disk_err
    ret

.disk_err:
.halt:
    cli
    hlt
    jmp .halt

[bits 32]
pm32_trampoline:
    mov ax, 0x10
    mov ds, ax
    mov es, ax
    mov fs, ax
    mov gs, ax
    mov ss, ax
    mov esp, 0x60000
    jmp 0x08:0x8000

align 4
dap_packet:
    db 16
    db 0
dap_count:  dw 0
dap_off:    dw 0
dap_seg:    dw 0
dap_lba_lo: dd 0
dap_lba_hi: dd 0

align 8
gdt32_start:
    dq 0x0000000000000000
    dq 0x00CF9A000000FFFF
    dq 0x00CF92000000FFFF
gdt32_end:

gdt32_desc:
    dw gdt32_end - gdt32_start - 1
    dd gdt32_start

times 510 - ($ - $$) db 0
dw 0xAA55