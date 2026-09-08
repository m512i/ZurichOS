;============================================================================
; ZurichOS El Torito (no-emulation) CD boot loader
;
; The BIOS loads this image (2048 bytes, per the boot catalog) to 0000:7C00
; in real mode and jumps to 07C0:0000 with DL = BIOS CD drive number.
;
; Responsibilities:
;   1. Probe the highest usable RAM end via E820 and derive mem_upper
;   2. Read the flat kernel image from the CD with int13h AH=42h (LBA reads, in
;      2048-byte CD blocks) into a 64 KiB bounce buffer at 0x80000
;   3. Switch to protected mode to copy each chunk to 0x100000 (1 MiB)
;   4. Build a minimal multiboot_info_t at 0x9000 (low memory, so the kernel
;      can re-base it to its higher-half mapping) and jump to the kernel
;      entry with EAX = MULTIBOOT_BOOTLOADER_MAGIC, EBX = &mbi.
;
; The kernel's own bootstrap (boot/multiboot.asm) performs all paging, so
; this loader leaves paging disabled and jumps straight to 0x100000.
;============================================================================

bits    16
org     0x7C00

%define BUFFER      0x080000       ; real-mode bounce buffer (max 64 KiB chunk)
%define BUFFER_SEG  0x8000         ; segment for the DAP (offset 0)
%define DEST        0x100000       ; physical load address of the kernel image
%define MBI         0x9000         ; multiboot_info_t location (low memory)
%define MAGIC       0x2BADB002
%define CHUNK_BLOCKS 32            ; max 32 CD blocks (64 KiB) per int13h call
%define SERIAL      0x3F8          ; COM1 (used for boot tracing only)

;------------------------------------------------------------------------------
; Entry
;------------------------------------------------------------------------------
entry:
    cli
    xor     ax, ax
    mov     ds, ax
    mov     es, ax
    mov     ss, ax
    mov     sp, 0x7B00
    mov     [boot_drive], dl
    call    serial_init
    mov     al, 'S'
    call    serial_putc

    ; enable A20: BIOS call then fast gate as a fallback
    mov     ax, 0x2401
    int     0x15
    in      al, 0x92
    or      al, 0x02
    and     al, 0xFE
    out     0x92, al
    mov     al, 'A'
    call    serial_putc

    call    probe_memory
    mov     al, 'E'
    call    serial_putc

    ;---- load the whole kernel image in CHUNK_BLOCKS-block chunks ----
    ; SeaBIOS INT13h for a raw CD (no emulation) addresses the disc in the
    ; CD's native 2048-byte blocks: the DAP LBA and count are both in
    ; 2048-byte units, and a single AH=42h call may transfer at most 64 KiB
    ; (32 blocks).  The "virtual 512-byte sector" convention only applies to
    ; the El Torito floppy/hard-disk *emulation* interfaces, not here.
    mov     ebx, [cfg_sectors]     ; 2048-byte blocks remaining (patched)
    xor     ecx, ecx               ; bytes loaded so far
.load:
    test    ebx, ebx
    jz      .load_done
    mov     edx, ebx
    cmp     edx, CHUNK_BLOCKS
    jbe     .chunk_ok
    mov     edx, CHUNK_BLOCKS
.chunk_ok:
    ; fill the DAP: lba = cfg_lba + (bytes_loaded >> 11), count in CD blocks
    mov     [dap_count], dx
    mov     eax, [cfg_lba]
    mov     esi, ecx
    shr     esi, 11
    add     eax, esi
    mov     [dap_lba], eax
    ; int13h AH=42h extended read (DS:SI -> DAP, DL = drive)
    push    ebx
    push    ecx
    push    edx
    mov     dl, [boot_drive]
    mov     si, dap
    mov     ah, 0x42
    int     0x13
    jc      fatal
    pop     edx
    pop     ecx
    pop     ebx
    ; copy BUFFER -> DEST + ecx, edx * 2048 bytes
    mov     esi, BUFFER
    mov     edi, DEST
    add     edi, ecx
    mov     [bytes_loaded], ecx      ; preserve cumulative count (rep movsd clobbers ECX)
    mov     eax, edx
    shl     eax, 11
    mov     ecx, eax
    shr     ecx, 2                 ; dwords
    call    copy_pm
    mov     eax, edx
    shl     eax, 11
    mov     ecx, [bytes_loaded]     ; restore cumulative, then add this chunk
    add     ecx, eax
    sub     ebx, edx
    jmp     .load
.load_done:
    mov     al, 'M'
    call    serial_putc

    ;---- build a minimal multiboot_info_t at MBI ----
    mov     dword [MBI + 0], 0x00000001        ; flags = MULTIBOOT_INFO_MEMORY
    mov     dword [MBI + 4], 640               ; mem_lower (KiB below 1 MiB)
    mov     eax, [mem_upper]
    mov     dword [MBI + 8], eax               ; mem_upper (KiB above 1 MiB)
    xor     eax, eax
    mov     ecx, 29
    mov     edi, MBI + 12
    rep     stosd                              ; zero the rest (ES = 0)

    ;---- enter protected mode, jump to the kernel entry ----
    mov     al, 'J'
    call    serial_putc
    mov     eax, MAGIC
    mov     ebx, MBI
    lgdt    [gdtr]
    mov     eax, cr0
    or      eax, 1
    mov     cr0, eax
    jmp     0x08:pm_kernel

bits    32
pm_kernel:
    mov     ax, 0x10
    mov     ds, ax
    mov     es, ax
    mov     ss, ax
    mov     esp, 0x9F000             ; scratch stack below the EBDA
    mov     eax, MAGIC
    mov     ebx, MBI
    mov     ecx, [cfg_entry]          ; entry offset within the flat image
    lea     ecx, [ecx + DEST]
    jmp     ecx

;------------------------------------------------------------------------------
; probe_memory: derive mem_upper from the largest usable E820 region end
;------------------------------------------------------------------------------
bits    16
probe_memory:
    xor     ebx, ebx
    xor     esi, esi               ; running max usable region end
.loop:
    mov     eax, 0x0000E820
    mov     edx, 0x534D4150
    mov     ecx, 24
    mov     di, 0x8800             ; ES = 0 -> linear 0x8800 (scratch)
    int     0x15
    jc      .done
    cmp     eax, 0x534D4150
    jne     .done
    mov     eax, [0x8810]          ; region type
    cmp     eax, 1
    je      .usable
    cmp     eax, 3                 ; ACPI reclaimable counts too
    jne     .next
.usable:
    mov     eax, [0x8800]          ; base (low)
    mov     ecx, [0x8808]          ; length (low)
    add     eax, ecx
    jc      .next                  ; end above 4 GiB: ignore
    cmp     eax, esi
    jbe     .next
    mov     esi, eax
.next:
    test    ebx, ebx
    jnz     .loop
.done:
    mov     eax, esi
    shr     eax, 10                ; KiB
    sub     eax, 1024              ; mem_upper = KiB above 1 MiB
    jns     .present
    xor     eax, eax
.present:
    mov     [mem_upper], eax
    ret

;------------------------------------------------------------------------------
; copy_pm: copy ECX dwords from ESI -> EDI using flat 32-bit segments
;------------------------------------------------------------------------------
copy_pm:
    pop     word [copy_pm_ret]       ; call copy_pm pushed a 16-bit return here
    lgdt    [gdtr]
    mov     eax, cr0
    or      eax, 1
    mov     cr0, eax
    jmp     0x08:copy_pm_32

bits    32
copy_pm_32:
    mov     eax, 0x10
    mov     ds, eax
    mov     es, eax
    rep     movsd
    jmp     0x18:copy_pm_16

bits    16
copy_pm_16:
    mov     eax, cr0
    and     eax, 0xFFFFFFFE
    mov     cr0, eax
    jmp     0x0000:copy_pm_rm      ; force CS = 0 so EIP stays linear

copy_pm_rm:
    xor     ax, ax
    mov     ds, ax
    mov     es, ax
    mov     ss, ax
    mov     sp, 0x7B00
    push    word [copy_pm_ret]
    ret

;------------------------------------------------------------------------------
; fatal: dump error code + drive over serial, print a message and halt
;------------------------------------------------------------------------------
fatal:
    mov     al, 0x0D
    call    serial_putc
    mov     al, 0x0A
    call    serial_putc
    mov     al, 'F'
    call    serial_putc
    mov     al, 'E'
    call    serial_putc
    mov     al, '='
    call    serial_putc
    mov     al, ah               ; int13h error code
    call    serial_hex8
    mov     al, 'D'
    call    serial_putc
    mov     al, 'L'
    call    serial_putc
    mov     al, '='
    call    serial_putc
    mov     al, [boot_drive]
    call    serial_hex8
    mov     al, 0x0D
    call    serial_putc
    mov     al, 0x0A
    call    serial_putc
    mov     si, fatal_msg
.print:
    lodsb
    test    al, al
    jz      .hang
    mov     ah, 0x0E
    int     0x10
    jmp     .print
.hang:
    cli
    hlt
    jmp     .hang

fatal_msg:  db 'ZOS: boot error', 0

;------------------------------------------------------------------------------
; serial_init: configure COM1 at 38400 baud, 8N1 (QEMU ignores baud, real
; hardware is set up properly; writes are harmless when no UART is present)
;------------------------------------------------------------------------------
serial_init:
    push    ax
    push    dx
    mov     dx, SERIAL + 3
    mov     al, 0x80
    out     dx, al                  ; DLAB on
    mov     dx, SERIAL + 0
    mov     al, 0x03
    out     dx, al                  ; divisor low (38400)
    mov     dx, SERIAL + 1
    mov     al, 0x00
    out     dx, al                  ; divisor high
    mov     dx, SERIAL + 3
    mov     al, 0x03
    out     dx, al                  ; 8N1, DLAB off
    mov     dx, SERIAL + 1
    mov     al, 0x00
    out     dx, al                  ; no interrupts
    pop     dx
    pop     ax
    ret

;------------------------------------------------------------------------------
; serial_putc: transmit AL over COM1, polling THR with a bounded wait
;------------------------------------------------------------------------------
serial_putc:
    push    eax
    push    ecx
    push    edx
    mov     ecx, 0x0000FFFF
.lp:
    mov     dx, SERIAL + 5
    in      al, dx
    test    al, 0x20
    jnz     .wr
    dec     ecx
    jnz     .lp
    pop     edx
    pop     ecx
    pop     eax
    ret
.wr:
    mov     dx, SERIAL
    mov     al, [esp + 8]           ; saved char (low byte of saved EAX)
    out     dx, al
    pop     edx
    pop     ecx
    pop     eax
    ret

;------------------------------------------------------------------------------
; serial_hex8 / serial_hex32: print AL / EAX as 2 / 8 lowercase hex digits
;------------------------------------------------------------------------------
serial_hex32:   ; print EAX as 8 lowercase hex digits (MSB first)
    push    eax
    push    ecx
    mov     ecx, 8
.nx:
    rol     eax, 4
    push    eax
    and     al, 0x0F
    call    serial_hexnyb
    pop     eax
    dec     ecx
    jnz     .nx
    pop     ecx
    pop     eax
    ret

serial_hex8:    ; print AL as 2 lowercase hex digits
    push    eax
    shr     al, 4
    call    serial_hexnyb
    pop     eax
    push    eax
    and     al, 0x0F
    call    serial_hexnyb
    pop     eax
    ret

serial_hexnyb:  ; print the low nibble of AL as a single hex digit
    add     al, '0'
    cmp     al, '9'
    jbe     serial_putc
    add     al, 7
    jmp     serial_putc

;------------------------------------------------------------------------------
; Data
;------------------------------------------------------------------------------
align   4
boot_drive: db 0
mem_upper:  dd 0
copy_pm_ret: dw 0
bytes_loaded: dd 0

; make_iso.py locates this marker and patches cfg_lba / cfg_sectors /
; cfg_entry below (entry offset in bytes within the flat kernel image).
marker:     db 'ZOSH', 0x01, 0x00, 0x00, 0x00
cfg_lba:    dd 0xDEADBEEF          ; absolute LBA of the kernel image
cfg_sectors: dd 0xDEADBEEF         ; total 2048-byte blocks of the kernel image
cfg_entry:  dd 0                   ; kernel entry offset within the image

dap:
    db 0x10, 0x00                  ; size, reserved
dap_count:   dw 0                  ; sectors
dap_offset:  dw 0x0000             ; buffer offset
dap_segment: dw BUFFER_SEG         ; buffer segment
dap_lba:     dq 0                  ; LBA (low dword written per chunk)

align   8
gdt:
    dq 0x0000000000000000                          ; null
    dq 0x00CF9A000000FFFF                          ; 0x08 code32 base0 / 4G
    dq 0x00CF92000000FFFF                          ; 0x10 data32 base0 / 4G
    dq 0x00009A000000FFFF                          ; 0x18 code16 base0 / 64K
gdt_end:
gdtr:
    dw gdt_end - gdt - 1
    dd gdt