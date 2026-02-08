; AP Trampoline Code - built as flat binary, embedded in .rodata
; APs start in real mode at physical address 0x8000
;
; Memory layout at 0x8000:
;   +0x000 - code start
;   +0xF00 - page directory physical address (4 bytes)
;   +0xF04 - GDT pointer (6 bytes: limit + base)
;   +0xF0A - stack top virtual address (4 bytes)
;   +0xF0E - entry point virtual address (4 bytes)
;   +0xF12 - boot flag (4 bytes)
; fucking hell
; Build as flat binary first, then wrap in ELF .rodata
; nasm -f bin -o ap_trampoline.bin ap_trampoline.asm
; But since we need ELF, we use raw db bytes.

section .rodata
global ap_trampoline_start
global ap_trampoline_end

; The trampoline is hand-assembled for execution at physical 0x8000.
; All absolute addresses are hardcoded to 0x8000-based values.

%define BASE 0x8000
%define DATA_OFF 0xF00

ap_trampoline_start:

; === 16-bit real mode (offset 0x00) ===
; AP wakes up in 16-bit real mode, CS:IP = 0x0800:0x0000 (physical 0x8000)

    ; cli
    db 0xFA

    ; xor ax, ax
    db 0x31, 0xC0
    ; mov ds, ax
    db 0x8E, 0xD8
    ; mov es, ax
    db 0x8E, 0xC0
    ; mov ss, ax
    db 0x8E, 0xD0

    ; lgdt [0x8F04]
    ; In 16-bit mode with ds=0, this loads from absolute address 0x8F04
    db 0x0F, 0x01, 0x16
    dw (BASE + DATA_OFF + 4)    ; 0x8F04

    ; mov eax, cr0
    db 0x0F, 0x20, 0xC0
    ; or al, 1  (set PE bit)
    db 0x0C, 0x01
    ; mov cr0, eax
    db 0x0F, 0x22, 0xC0

    ; Pad to offset 0x20 (current offset = 0x1E, need 2 bytes)
    db 0x90, 0x90               ; 2x NOP

    ; Far jump to 32-bit protected mode
    ; Far jump is at offset 0x20, 8 bytes long, so 32-bit code at 0x28
    db 0x66, 0xEA
    dd (BASE + 0x28)            ; 0x00008028
    dw 0x0008                   ; kernel code selector

; === 32-bit protected mode (offset 0x28) ===

    ; mov eax, 0x10
    db 0xB8
    dd 0x00000010
    ; mov ds, ax
    db 0x8E, 0xD8
    ; mov es, ax
    db 0x8E, 0xC0
    ; mov fs, ax
    db 0x8E, 0xE0
    ; mov gs, ax
    db 0x8E, 0xE8
    ; mov ss, ax
    db 0x8E, 0xD0

    ; Load parameters into registers BEFORE enabling paging
    ; mov ebx, [0x8F00]  (page directory phys addr)
    db 0x8B, 0x1D
    dd (BASE + DATA_OFF)        ; 0x00008F00
    ; mov esp, [0x8F0A]  (stack top, virtual)
    db 0x8B, 0x25
    dd (BASE + DATA_OFF + 0x0A) ; 0x00008F0A
    ; mov esi, [0x8F0E]  (entry point, virtual)
    db 0x8B, 0x35
    dd (BASE + DATA_OFF + 0x0E) ; 0x00008F0E

    ; Enable paging
    ; mov cr3, ebx
    db 0x0F, 0x22, 0xDB
    ; mov eax, cr0
    db 0x0F, 0x20, 0xC0
    ; or eax, 0x80000000
    db 0x0D
    dd 0x80000000
    ; mov cr0, eax
    db 0x0F, 0x22, 0xC0

    ; Paging is on. Identity map at PDE[0] lets us keep executing.
    ; Signal BSP via kernel virtual address: [0xC0000000 + 0x8F12]
    ; mov dword [0xC0008F12], 1
    db 0xC7, 0x05
    dd (0xC0000000 + BASE + DATA_OFF + 0x12)
    dd 1

    ; Jump to C entry point (virtual address in esi)
    ; jmp esi
    db 0xFF, 0xE6

    ; Hang (should never reach)
    db 0xFA                     ; cli
    db 0xF4                     ; hlt
    db 0xEB, 0xFC               ; jmp $-2

ap_trampoline_end:
