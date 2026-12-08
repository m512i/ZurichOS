/* ELF Loader
 * Full Ring 3 UM support
 */

#include <kernel/elf.h>
#include <kernel/scheduler.h>
#include <kernel/process.h>
#include <kernel/kernel.h>
#include <fs/vfs.h>
#include <mm/pmm.h>
#include <mm/vmm.h>
#include <mm/heap.h>
#include <drivers/serial.h>
#include <drivers/vga.h>
#include <string.h>
#include <arch/x86/gdt.h>
#include <syscall/syscall.h>
#include <mm/usrheap.h>

/* UM layout - must be below 0xC0000000 for Ring 3 access */
#define USER_STACK_TOP   0xBFFFF000
#define USER_STACK_SIZE  0x00010000

user_process_t *elf_load_from_memory(const uint8_t *data, uint32_t size)
{
    if (size < sizeof(elf_header_t)) {
        serial_puts("[ELF] File too small\n");
        return NULL;
    }

    elf_header_t *hdr = (elf_header_t *)data;

    if (hdr->e_ident[EI_MAG0] != 0x7F ||
        hdr->e_ident[EI_MAG1] != 'E' ||
        hdr->e_ident[EI_MAG2] != 'L' ||
        hdr->e_ident[EI_MAG3] != 'F') {
        serial_puts("[ELF] Invalid magic number\n");
        return NULL;
    }

    if (hdr->e_ident[EI_CLASS] != ELFCLASS32) {
        serial_puts("[ELF] Not 32-bit ELF\n");
        return NULL;
    }

    if (hdr->e_ident[EI_DATA] != ELFDATA2LSB) {
        serial_puts("[ELF] Not little-endian\n");
        return NULL;
    }

    if (hdr->e_machine != EM_386) {
        serial_puts("[ELF] Not i386\n");
        return NULL;
    }

    if (hdr->e_type != ET_EXEC) {
        serial_puts("[ELF] Not executable\n");
        return NULL;
    }

    serial_puts("[ELF] Valid ELF header\n");
    serial_puts("[ELF] Entry point: 0x");
    char hex[9];
    for (int k = 7; k >= 0; k--) {
        int nibble = (hdr->e_entry >> (k * 4)) & 0xF;
        hex[7-k] = nibble < 10 ? '0' + nibble : 'A' + nibble - 10;
    }
    hex[8] = '\0';
    serial_puts(hex);
    serial_puts("\n");

    user_process_t *proc = (user_process_t *)kmalloc(sizeof(user_process_t));
    if (!proc) {
        return NULL;
    }

    memset(proc, 0, sizeof(user_process_t));
    strcpy(proc->name, "user");

    /* Build a private address space for this image.  The kernel half is
     * shared; the user half starts empty, so loading one program no longer
     * overwrites the program that launched it. */
    uint32_t pd_phys = vmm_create_pagedir();
    if (!pd_phys) {
        serial_puts("[ELF] Failed to allocate page directory\n");
        kfree(proc);
        return NULL;
    }
    uint32_t old_cr3 = vmm_get_pagedir_phys();
    vmm_switch_pagedir(pd_phys);

    elf_phdr_t *phdrs = (elf_phdr_t *)(data + hdr->e_phoff);

    uint32_t seg_top = 0;

    for (int i = 0; i < hdr->e_phnum; i++) {
        if (phdrs[i].p_type == PT_LOAD) {
            uint32_t vaddr = phdrs[i].p_vaddr;
            uint32_t filesz = phdrs[i].p_filesz;
            uint32_t memsz = phdrs[i].p_memsz;
            uint32_t offset = phdrs[i].p_offset;

            serial_puts("[ELF] Loading segment to 0x");
            for (int k = 7; k >= 0; k--) {
                int nibble = (vaddr >> (k * 4)) & 0xF;
                hex[7-k] = nibble < 10 ? '0' + nibble : 'A' + nibble - 10;
            }
            serial_puts(hex);
            serial_puts("\n");

            uint32_t page_start = vaddr & ~0xFFF;
            uint32_t page_end = (vaddr + memsz + 0xFFF) & ~0xFFF;

            if (page_end > seg_top) {
                seg_top = page_end;
            }

            serial_puts("[ELF] Mapping pages from 0x");
            for (int k = 7; k >= 0; k--) {
                int nibble = (page_start >> (k * 4)) & 0xF;
                hex[7-k] = nibble < 10 ? '0' + nibble : 'A' + nibble - 10;
            }
            serial_puts(hex);
            serial_puts(" to 0x");
            for (int k = 7; k >= 0; k--) {
                int nibble = (page_end >> (k * 4)) & 0xF;
                hex[7-k] = nibble < 10 ? '0' + nibble : 'A' + nibble - 10;
            }
            serial_puts(hex);
            serial_puts("\n");

            for (uint32_t addr = page_start; addr < page_end; addr += 0x1000) {
                uint32_t phys = pmm_alloc_frame();
                if (!phys) {
                    serial_puts("[ELF] Out of memory\n");
                    goto load_fail;
                }
                vmm_map_page(addr, phys, PAGE_PRESENT | PAGE_WRITE | PAGE_USER);
            }

            if (filesz > 0) {
                memcpy((void *)vaddr, data + offset, filesz);
            }

            if (memsz > filesz) {
                memset((void *)(vaddr + filesz), 0, memsz - filesz);
            }
        }
    }

    proc->entry = hdr->e_entry;
    proc->init_array = 0;
    proc->init_array_size = 0;
    proc->fini_array = 0;
    proc->fini_array_size = 0;

    proc->seg_top = (seg_top + 0xFFF) & ~0xFFF;
    if (seg_top > 0) {
        serial_puts("[ELF] User break set to 0x");
        char hb[9];
        uint32_t b = seg_top;
        for (int k = 7; k >= 0; k--) {
            int nibble = (b >> (k * 4)) & 0xF;
            hb[7-k] = nibble < 10 ? '0' + nibble : 'A' + nibble - 10;
        }
        hb[8] = '\0';
        serial_puts(hb);
        serial_puts("\n");
    }

    if (hdr->e_shoff != 0 && hdr->e_shnum > 0) {
        elf_shdr_t *shdrs = (elf_shdr_t *)(data + hdr->e_shoff);
        const char *shstrtab = NULL;

        if (hdr->e_shstrndx < hdr->e_shnum) {
            shstrtab = (const char *)(data + shdrs[hdr->e_shstrndx].sh_offset);
        }

        uint32_t ctors_start = 0xFFFFFFFF;
        uint32_t ctors_end = 0;
        uint32_t dtors_start = 0xFFFFFFFF;
        uint32_t dtors_end = 0;

        for (int i = 0; i < hdr->e_shnum; i++) {
            if (shdrs[i].sh_type == SHT_INIT_ARRAY) {
                proc->init_array = shdrs[i].sh_addr;
                proc->init_array_size = shdrs[i].sh_size;
                serial_puts("[ELF] Found .init_array\n");
            } else if (shdrs[i].sh_type == SHT_FINI_ARRAY) {
                proc->fini_array = shdrs[i].sh_addr;
                proc->fini_array_size = shdrs[i].sh_size;
                serial_puts("[ELF] Found .fini_array\n");
            }

            if (shstrtab && shdrs[i].sh_name != 0) {
                const char *name = shstrtab + shdrs[i].sh_name;
                if (name[0] == '.' && name[1] == 'c' && name[2] == 't' &&
                    name[3] == 'o' && name[4] == 'r' && name[5] == 's') {
                    if (shdrs[i].sh_addr < ctors_start) ctors_start = shdrs[i].sh_addr;
                    if (shdrs[i].sh_addr + shdrs[i].sh_size > ctors_end)
                        ctors_end = shdrs[i].sh_addr + shdrs[i].sh_size;
                    serial_puts("[ELF] Found .ctors section\n");
                }
                if (name[0] == '.' && name[1] == 'd' && name[2] == 't' &&
                    name[3] == 'o' && name[4] == 'r' && name[5] == 's') {
                    if (shdrs[i].sh_addr < dtors_start) dtors_start = shdrs[i].sh_addr;
                    if (shdrs[i].sh_addr + shdrs[i].sh_size > dtors_end)
                        dtors_end = shdrs[i].sh_addr + shdrs[i].sh_size;
                    serial_puts("[ELF] Found .dtors section\n");
                }
            }
        }

        if (proc->init_array == 0 && ctors_start != 0xFFFFFFFF) {
            proc->init_array = ctors_start;
            proc->init_array_size = ctors_end - ctors_start;
            serial_puts("[ELF] Using .ctors as init_array at 0x");
            for (int k = 7; k >= 0; k--) {
                int nibble = (ctors_start >> (k * 4)) & 0xF;
                hex[7-k] = nibble < 10 ? '0' + nibble : 'A' + nibble - 10;
            }
            serial_puts(hex);
            serial_puts("\n");
        }

        if (proc->fini_array == 0 && dtors_start != 0xFFFFFFFF) {
            proc->fini_array = dtors_start;
            proc->fini_array_size = dtors_end - dtors_start;
            serial_puts("[ELF] Using .dtors as fini_array\n");
        }
    }

    /* Allocate user stack with USER flag
     * Stack grows DOWN, so we map from stack_base to stack_top
     * and set ESP to stack_top */
    uint32_t stack_base = USER_STACK_TOP - USER_STACK_SIZE;

    serial_puts("[ELF] Mapping user stack from 0x");
    for (int k = 7; k >= 0; k--) {
        int nibble = (stack_base >> (k * 4)) & 0xF;
        hex[7-k] = nibble < 10 ? '0' + nibble : 'A' + nibble - 10;
    }
    serial_puts(hex);
    serial_puts(" to 0x");
    for (int k = 7; k >= 0; k--) {
        int nibble = (USER_STACK_TOP >> (k * 4)) & 0xF;
        hex[7-k] = nibble < 10 ? '0' + nibble : 'A' + nibble - 10;
    }
    serial_puts(hex);
    serial_puts("\n");

    for (uint32_t addr = stack_base; addr < USER_STACK_TOP; addr += 0x1000) {
        uint32_t phys = pmm_alloc_frame();
        if (!phys) {
            serial_puts("[ELF] Out of memory for stack\n");
            goto load_fail;
        }
        vmm_map_page(addr, phys, PAGE_PRESENT | PAGE_WRITE | PAGE_USER);
    }
    proc->stack_top = USER_STACK_TOP - 16;
    proc->page_dir = pd_phys;
    proc->seg_top = (seg_top + 0xFFF) & ~0xFFF;

    vmm_switch_pagedir(old_cr3);
    serial_puts("[ELF] Loaded successfully\n");
    return proc;

load_fail:
    vmm_switch_pagedir(old_cr3);
    vmm_destroy_pagedir(pd_phys);
    kfree(proc);
    return NULL;
}

user_process_t *elf_load_from_file(const char *path)
{
    vfs_node_t *node = vfs_lookup(path);
    if (!node) {\
        node = vfs_finddir(vfs_get_root(), path);
    }
    if (!node) {
        return NULL;
    }

    uint32_t size = node->length;
    if (size == 0) {
        serial_puts("[ELF] Empty file\n");
        return NULL;
    }

    uint8_t *buffer = (uint8_t *)kmalloc(size);
    if (!buffer) {
        serial_puts("[ELF] Out of memory\n");
        return NULL;
    }

    if (vfs_read(node, 0, size, buffer) != (int)size) {
        serial_puts("[ELF] Read failed\n");
        kfree(buffer);
        return NULL;
    }

    user_process_t *proc = elf_load_from_memory(buffer, size);

    kfree(buffer);

    if (proc) {
        const char *base = path;
        for (const char *p = path; *p; p++) {
            if (*p == '/' || *p == '\\') base = p + 1;
        }
        if (*base) {
            strncpy(proc->name, base, sizeof(proc->name) - 1);
            proc->name[sizeof(proc->name) - 1] = '\0';
        }
    }

    return proc;
}

void elf_execute(user_process_t *proc)
{
    /* Each program now runs in its own page directory.  The launcher's user
     * pages survive underneath, so a Ring-3 desktop can launch Doom and
     * simply resume its own event loop when Doom exits. */
    task_t *caller_task = task_current();
    uint32_t caller_cr3 = vmm_get_pagedir_phys();
    uint32_t saved_park_base = g_kernel_park_base;
    uint32_t saved_user_frame_base = g_user_frame_base;

    process_t *parent_proc = process_current();
    uint32_t parent_pid = parent_proc ? parent_proc->pid : 1;

    uint32_t pid = process_create(proc->name, parent_pid);
    uint32_t caller_pid = parent_pid;
    process_t *kernel_proc = NULL;
    if (pid > 0) {
        process_set_current(pid);
        kernel_proc = process_get(pid);
        kernel_proc->page_directory = proc->page_dir;
        kernel_proc->usr_break = proc->seg_top;
        kernel_proc->state = PROC_STATE_RUNNING;
        serial_puts("[ELF] Created process with PID ");
        char pidbuf[12];
        int pi = 0;
        uint32_t pn = pid;
        if (pn == 0) pidbuf[pi++] = '0';
        else while (pn > 0) { pidbuf[pi++] = '0' + (pn % 10); pn /= 10; }
        pidbuf[pi] = '\0';
        for (int j = 0; j < pi / 2; j++) { char t = pidbuf[j]; pidbuf[j] = pidbuf[pi-1-j]; pidbuf[pi-1-j] = t; }
        serial_puts(pidbuf);
        serial_puts("\n");
    }

    serial_puts("[ELF] Executing in Ring 3 at 0x");
    char hex[9];
    for (int k = 7; k >= 0; k--) {
        int nibble = (proc->entry >> (k * 4)) & 0xF;
        hex[7-k] = nibble < 10 ? '0' + nibble : 'A' + nibble - 10;
    }
    hex[8] = '\0';
    serial_puts(hex);
    serial_puts("\n");

    /* Set up kernel stack for this process in TSS
     * When returning from UM, CPU will use this stack */
    extern void gdt_set_kernel_stack(uint32_t stack);

    uint32_t *kstack_base = (uint32_t *)kmalloc(32768);
    if (!kstack_base) {
        serial_puts("[ELF] Out of memory for kernel stack\n");
        if (kernel_proc) kernel_proc->state = PROC_STATE_UNUSED;
        elf_free_process(proc);
        task_set_current(caller_task ? caller_task : task_primary());
        process_set_current(caller_pid);
        return;
    }
    uint32_t kernel_stack = (uint32_t)kstack_base + 32768;

    if (kernel_proc) {
        kernel_proc->kernel_stack = (uint32_t)kstack_base;
        kernel_proc->elf_proc = proc;
    }

    serial_puts("[ELF] Kernel stack for TSS: 0x");
    char hex3[9];
    for (int k = 7; k >= 0; k--) {
        int nibble = (kernel_stack >> (k * 4)) & 0xF;
        hex3[7-k] = nibble < 10 ? '0' + nibble : 'A' + nibble - 10;
    }
    hex3[8] = '\0';
    serial_puts(hex3);
    serial_puts("\n");

    gdt_set_kernel_stack(kernel_stack);

    if (proc->page_dir)
        vmm_switch_pagedir(proc->page_dir);

    /* Call constructors from kernel mode before jumping to UM
     * The .ctors section is already mapped in user space, we can read it */
    if (proc->init_array != 0 && proc->init_array_size > 0) {
        serial_puts("[ELF] Calling constructors from .ctors...\n");
        uint32_t num_ctors = proc->init_array_size / 4;
        uint32_t *ctor_table = (uint32_t *)proc->init_array;

        for (uint32_t i = 0; i < num_ctors; i++) {
            uint32_t ctor_addr = ctor_table[i];
            if (ctor_addr != 0 && ctor_addr != 0xFFFFFFFF) {
                serial_puts("[ELF] Calling ctor at 0x");
                char h[9];
                for (int k = 7; k >= 0; k--) {
                    int nibble = (ctor_addr >> (k * 4)) & 0xF;
                    h[7-k] = nibble < 10 ? '0' + nibble : 'A' + nibble - 10;
                }
                h[8] = '\0';
                serial_puts(h);
                serial_puts("\n");

                typedef void (*ctor_fn_t)(void);
                ctor_fn_t fn = (ctor_fn_t)ctor_addr;
                fn();
            }
        }
        serial_puts("[ELF] Constructors complete\n");
    }

    uint32_t user_esp = proc->stack_top;
    uint32_t user_eip = proc->entry;

    serial_puts("[ELF] User ESP: 0x");
    char hex2[9];
    for (int k = 7; k >= 0; k--) {
        int nibble = (user_esp >> (k * 4)) & 0xF;
        hex2[7-k] = nibble < 10 ? '0' + nibble : 'A' + nibble - 10;
    }
    hex2[8] = '\0';
    serial_puts(hex2);
    serial_puts("\n");

    serial_puts("[ELF] Jumping to user mode...\n");

    /* New: the process becomes a scheduler task with an ISR-style epilogue
     * frame on its own kernel stack. The kernel driver loop (tid0, i.e. the
     * shell/desktop that called elf_execute) parks itself the same way and
     * re-enters the process each time the timer ISR preempts it. */
    task_t *ut = task_alloc_user_slot(proc->name, pid);
    if (!ut) {
        serial_puts("[ELF] ERROR: no free scheduler task slot, aborting launch\n");
        vmm_switch_pagedir(caller_cr3);
        if (kernel_proc) {
            if (kernel_proc->kernel_stack) {
                kfree((void *)kernel_proc->kernel_stack);
                kernel_proc->kernel_stack = 0;
            }
            if (kernel_proc->elf_proc) {
                elf_free_process((user_process_t *)kernel_proc->elf_proc);
                kernel_proc->elf_proc = NULL;
            }
            kernel_proc->state = PROC_STATE_UNUSED;
        } else {
            elf_free_process(proc);
        }
        task_set_current(caller_task ? caller_task : task_primary());
        process_set_current(caller_pid);
        return;
    }
    if (kernel_proc) {
        kernel_proc->ktask = ut;
    }
    task_set_current(ut);

    /* Build the process's first-entry frame exactly as the CPU would leave it
     * after an interrupt from ring 3: 32B pusha + 8B err/vec + 20B HW frame. */
    uint32_t fb = kernel_stack - 60;
    uint32_t *f = (uint32_t *)fb;
    for (int w = 0; w < 8; w++) f[w] = 0;   /* edi,esi,ebp,esp,ebx,edx,ecx,eax */
    f[8]  = 0;          /* err */
    f[9]  = 0;          /* vec */
    f[10] = user_eip;   /* eip */
    f[11] = 0x3B;       /* cs  = 0x38 | RPL3 */
    f[12] = 0x202;      /* eflags: IF enabled */
    f[13] = user_esp;   /* user esp */
    f[14] = 0x43;       /* ss  = 0x40 | RPL3 */
    ut->esp = fb;

    serial_puts("[USER] Entering ring 3 (preemptable task ");
    {
        char tbuf[12];
        int ti = 0;
        uint32_t tn = ut->tid;
        if (tn == 0) tbuf[ti++] = '0';
        else while (tn > 0) { tbuf[ti++] = '0' + (tn % 10); tn /= 10; }
        tbuf[ti] = '\0';
        for (int tj = 0; tj < ti / 2; tj++) { char t = tbuf[tj]; tbuf[tj] = tbuf[ti-1-tj]; tbuf[ti-1-tj] = t; }
        serial_puts(tbuf);
    }
    serial_puts(")...\n");

    /* Driver loop: park tid0, run the process. When the timer ISR preempts
     * it we land right back here (still on tid0's kernel stack), run a tiny
     * kernel slice, then re-enter the process exactly where it stopped.
     * sys_exit resumes us here too; the process is then a zombie and we
     * clean up and return to the caller that launched the program. */
    for (;;) {
        g_user_frame_base = ut->esp;
        user_task_enter();

        user_sched_slice();

        if (!kernel_proc ||
            kernel_proc->state == PROC_STATE_ZOMBIE ||
            kernel_proc->state == PROC_STATE_UNUSED ||
            ut->state == TASK_STATE_ZOMBIE) {
            break;
        }
    }

    serial_puts("[ELF] Process finished, cleaning up\n");

    /* Back to the launcher's address space before tearing the child down. fuck that child.*/
    vmm_switch_pagedir(caller_cr3);

    if (ut) {
        task_free_user_slot(ut);
    }
    if (kernel_proc) {
        kernel_proc->ktask = NULL;
        if (kernel_proc->kernel_stack) {
            kfree((void *)kernel_proc->kernel_stack);
            kernel_proc->kernel_stack = 0;
        }
        if (kernel_proc->elf_proc) {
            elf_free_process((user_process_t *)kernel_proc->elf_proc);
            kernel_proc->elf_proc = NULL;
        }
        kernel_proc->state = PROC_STATE_UNUSED;
    } else {
        elf_free_process(proc);
    }

    task_set_current(caller_task ? caller_task : task_primary());
    process_set_current(caller_pid);
    g_kernel_park_base = saved_park_base;
    g_user_frame_base = saved_user_frame_base;

    /* Restore the TSS kernel stack to the caller's own stack so any ring-3
     * transition after the freed process's stack is gone still has a valid
     * ESP0 (otherwise the next int 0x80 would use freed memory). */
    {
        process_t *caller_proc = process_get(caller_pid);
        if (caller_proc && caller_proc->kernel_stack) {
            gdt_set_kernel_stack((uint32_t)caller_proc->kernel_stack + 32768);
        }
    }

    return;
}

void elf_free_process(user_process_t *proc)
{
    if (!proc) return;

    if (proc->page_dir) {
        vmm_destroy_pagedir(proc->page_dir);
        proc->page_dir = 0;
    }

    kfree(proc);
}
