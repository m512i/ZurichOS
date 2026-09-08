; User-mode task switching primitives.
;
; A ring-3 process is represented as a scheduler task whose saved esp points
; at an ISR-style epilogue frame on the process's own kernel stack:
;
;   [pusha: edi,esi,ebp,esp,ebx,edx,ecx,eax]  (32 bytes)
;   [err] [vec]                               (8 bytes)
;   [eip] [cs] [eflags] [useresp] [ss]        (HW iret frame, 20 bytes)
;
; Resuming such a frame is exactly the tail of isr_common_stub:
;   popa; add esp, 8; iret
;
; The kernel driver loop (tid0, i.e. the shell/desktop that launched the
; process) parks itself the same way, so ONE resume path switches either way.

[bits 32]

extern g_kernel_park_base
extern g_user_frame_base

section .text

; void user_task_enter(void)
; Park the current kernel driver loop (tid0) with its own epilogue anchor,
; then jump to the ring-3 process whose frame base is g_user_frame_base.
; The parked kernel loop resumes at label .kresume (then 'ret' returns into
; the caller of user_task_enter, i.e. elf_execute's driver loop).
global user_task_enter
user_task_enter:
    cli
    pushfd
    push dword 0x08      ; CS (kernel code)
    push dword .kresume  ; EIP
    push dword 0         ; err
    push dword 0         ; vec
    pusha
    mov eax, g_kernel_park_base
    mov [eax], esp       ; remember this frame base (tid0 resumed from here)
    mov eax, g_user_frame_base
    mov esp, [eax]       ; switch to the ring-3 process frame
    popa
    add esp, 8
    iret
.kresume:
    sti
    ret

; void user_resume_kernel(void)
; Resume the parked kernel driver loop (tid0) from any kernel context: the
; timer-ISR user preemption path, or a ring-3 process's sys_exit.
; Never returns to the caller.
global user_resume_kernel
user_resume_kernel:
    mov eax, g_kernel_park_base
    mov esp, [eax]
    popa
    add esp, 8
    iret