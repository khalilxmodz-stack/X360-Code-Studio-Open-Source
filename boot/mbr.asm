BITS 16
ORG 0x7C00

start:
    cli
    xor ax, ax
    mov ds, ax
    mov ss, ax
    mov sp, 0x7C00
    sti
    mov [boot_drive], dl

    mov si, 0x7DBE
    mov cx, 4
.find_active:
    cmp byte [si], 0x80
    je .active_found
    add si, 16
    loop .find_active
    jmp .boot_error

.active_found:
    mov eax, [si + 8]
    mov [dap_lba], eax
    mov dword [dap_lba + 4], 0
    mov si, dap
    mov dl, [boot_drive]
    mov ah, 0x42
    int 0x13
    jnc .boot_partition

    ; Older BIOS fallback: use the partition's start CHS address.
    mov si, 0x7DBE
    mov cx, 4
.find_active_chs:
    cmp byte [si], 0x80
    je .chs_found
    add si, 16
    loop .find_active_chs
    jmp .boot_error

.chs_found:
    mov dh, [si + 1]
    mov cl, [si + 2]
    mov ch, [si + 3]
    mov bx, 0x7C00
    mov ax, 0x0201
    mov dl, [boot_drive]
    int 0x13
    jc .boot_error

.boot_partition:
    mov dl, [boot_drive]
    jmp 0x0000:0x7C00

.boot_error:
    mov si, error_text
.print_error:
    lodsb
    test al, al
    jz .halt
    mov ah, 0x0E
    xor bh, bh
    int 0x10
    jmp .print_error
.halt:
    int 0x18
    cli
    hlt
    jmp .halt

boot_drive:
    db 0

align 4
dap:
    db 0x10, 0
    dw 1
    dw 0x7C00
    dw 0
dap_lba:
    dq 0

error_text:
    db 'KIX USB boot error', 0

times 446 - ($ - $$) db 0
