bits 32

section .text

global _start
extern main

_start:
    xor ebp, ebp
    
    ; For now, kernel doesn't push argc/argv for most programs
    ; Call main with argc=0, argv=NULL
    and esp, 0xFFFFFFF0
    push 0              ; argv = NULL
    push 0              ; argc = 0
    call main
    
    ; Exit with main's return value
    mov ebx, eax
    mov eax, 0          ; SYS_EXIT
    int 0x80
    
    ; Should never reach here
    jmp $
