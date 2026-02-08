/* SMP (Symmetric Multi-Processing) Support
 * CPU discovery, AP startup via INIT/SIPI, per-CPU data, IPI, TLB shootdown
 */

#include <kernel/smp.h>
#include <kernel/kernel.h>
#include <acpi/acpi.h>
#include <apic/lapic.h>
#include <arch/x86/gdt.h>
#include <arch/x86/idt.h>
#include <mm/pmm.h>
#include <mm/vmm.h>
#include <mm/heap.h>
#include <sync/spinlock.h>
#include <sync/atomic.h>
#include <kernel/scheduler.h>
#include <drivers/serial.h>
#include <string.h>

/* AP trampoline symbols (from ap_trampoline.asm) */
extern uint8_t ap_trampoline_start[];
extern uint8_t ap_trampoline_end[];

/* IPI assembly stubs (from isr.asm) */
extern void irq240(void);
extern void irq241(void);
extern void irq242(void);
extern void irq243(void);

/* Forward declarations for IPI handlers */
static void ipi_reschedule_irq(registers_t *regs);
static void ipi_tlb_irq(registers_t *regs);
static void ipi_halt_irq(registers_t *regs);

/* BSP's page directory (from boot code) */
extern uint32_t boot_page_directory[];

/* Global SMP state */
per_cpu_t   cpu_data[MAX_CPUS];
uint32_t    cpu_count = 0;
uint32_t    cpu_online_count = 0;
uint32_t    bsp_apic_id = 0;

static spinlock_t smp_lock = SPINLOCK_INIT;

/* TLB shootdown state */
static volatile uint32_t tlb_shootdown_addr = 0;
static volatile uint32_t tlb_shootdown_pages = 0;
static atomic_t tlb_shootdown_pending = ATOMIC_INIT(0);
static spinlock_t tlb_lock = SPINLOCK_INIT;

/* Trampoline data offsets (must match ap_trampoline.asm) */
#define AP_TRAMPOLINE_ADDR  0x8000
#define AP_PAGE_DIR_OFF     0x0F00
#define AP_GDT_PTR_OFF      0x0F04
#define AP_STACK_OFF        0x0F0A
#define AP_ENTRY_OFF        0x0F0E
#define AP_FLAG_OFF         0x0F12

/* Per-CPU parameter mailboxes at physical 0x9000 + cpu_id * 0x100 */
#define AP_PARAM_BASE       0x9000
#define AP_PARAM_STRIDE     0x100
/* Offsets within each per-CPU param block */
#define PARAM_FLAG_OFF      0x00    /* 4 bytes: boot flag */
#define PARAM_CPU_ID_OFF    0x04    /* 4 bytes: cpu_id hint */

/* Map logical CPU ID from APIC ID */
static int apic_to_cpu[256];

static void delay_us(uint32_t us)
{
    /* Rough busy-wait delay. ~1us per iteration at ~1GHz */
    for (volatile uint32_t i = 0; i < us * 100; i++) {
        __asm__ volatile("pause");
    }
}

per_cpu_t *smp_get_current_cpu(void)
{
    if (!lapic_is_enabled()) return &cpu_data[0];
    uint32_t apic_id = lapic_get_id();
    int cpu_id = apic_to_cpu[apic_id];
    if (cpu_id < 0 || (uint32_t)cpu_id >= cpu_count) return &cpu_data[0];
    return &cpu_data[cpu_id];
}

uint32_t smp_get_cpu_id(void)
{
    return smp_get_current_cpu()->cpu_id;
}

int smp_is_bsp(void)
{
    return smp_get_current_cpu()->is_bsp;
}

uint32_t smp_get_cpu_count(void)
{
    return cpu_count;
}

uint32_t smp_get_online_count(void)
{
    return cpu_online_count;
}

per_cpu_t *smp_get_cpu(uint32_t cpu_id)
{
    if (cpu_id >= cpu_count) return NULL;
    return &cpu_data[cpu_id];
}

void smp_init(void)
{
    serial_puts("[SMP] Initializing SMP\n");

    memset(cpu_data, 0, sizeof(cpu_data));
    memset(apic_to_cpu, 0xFF, sizeof(apic_to_cpu));

    bsp_apic_id = lapic_get_id();

    uint32_t acpi_cpus = acpi_get_cpu_count();
    if (acpi_cpus == 0) {
        /* No MADT CPUs found, assume single CPU */
        cpu_count = 1;
        cpu_data[0].cpu_id = 0;
        cpu_data[0].apic_id = bsp_apic_id;
        cpu_data[0].state = CPU_STATE_ONLINE;
        cpu_data[0].is_bsp = 1;
        spinlock_init(&cpu_data[0].run_queue_lock);
        apic_to_cpu[bsp_apic_id] = 0;
        cpu_online_count = 1;
        serial_puts("[SMP] Single CPU mode\n");
        return;
    }

    /* Populate cpu_data from ACPI MADT, BSP first */
    cpu_count = 0;

    /* Add BSP as CPU 0 */
    for (uint32_t i = 0; i < acpi_cpus; i++) {
        uint8_t apic_id;
        if (acpi_get_cpu_apic_id(i, &apic_id) == 0 && apic_id == bsp_apic_id) {
            cpu_data[0].cpu_id = 0;
            cpu_data[0].apic_id = bsp_apic_id;
            cpu_data[0].state = CPU_STATE_ONLINE;
            cpu_data[0].is_bsp = 1;
            spinlock_init(&cpu_data[0].run_queue_lock);
            apic_to_cpu[bsp_apic_id] = 0;
            cpu_count = 1;
            break;
        }
    }

    if (cpu_count == 0) {
        /* BSP not found in MADT, add it manually */
        cpu_data[0].cpu_id = 0;
        cpu_data[0].apic_id = bsp_apic_id;
        cpu_data[0].state = CPU_STATE_ONLINE;
        cpu_data[0].is_bsp = 1;
        spinlock_init(&cpu_data[0].run_queue_lock);
        apic_to_cpu[bsp_apic_id] = 0;
        cpu_count = 1;
    }

    /* Add APs */
    for (uint32_t i = 0; i < acpi_cpus && cpu_count < MAX_CPUS; i++) {
        uint8_t apic_id;
        if (acpi_get_cpu_apic_id(i, &apic_id) != 0) continue;
        if (apic_id == bsp_apic_id) continue;   /* Skip BSP */

        uint32_t idx = cpu_count;
        cpu_data[idx].cpu_id = idx;
        cpu_data[idx].apic_id = apic_id;
        cpu_data[idx].state = CPU_STATE_OFFLINE;
        cpu_data[idx].is_bsp = 0;
        spinlock_init(&cpu_data[idx].run_queue_lock);
        apic_to_cpu[apic_id] = idx;
        cpu_count++;
    }

    cpu_online_count = 1;  /* Only BSP is online so far */

    /* Register IPI IDT gates */
    idt_set_handler(IPI_VECTOR_RESCHED, (uint32_t)irq240, 0x08, IDT_KERNEL_INT);
    idt_set_handler(IPI_VECTOR_TLB,     (uint32_t)irq241, 0x08, IDT_KERNEL_INT);
    idt_set_handler(IPI_VECTOR_HALT,    (uint32_t)irq242, 0x08, IDT_KERNEL_INT);
    idt_set_handler(IPI_VECTOR_CALL,    (uint32_t)irq243, 0x08, IDT_KERNEL_INT);

    /* Register IPI C handlers */
    register_interrupt_handler(IPI_VECTOR_RESCHED, ipi_reschedule_irq);
    register_interrupt_handler(IPI_VECTOR_TLB,     ipi_tlb_irq);
    register_interrupt_handler(IPI_VECTOR_HALT,    ipi_halt_irq);

    serial_printf("[SMP] Discovered %d CPU(s), BSP APIC ID=%d\n", cpu_count, bsp_apic_id);
}

void smp_start_aps(void)
{
    if (cpu_count <= 1) {
        serial_puts("[SMP] No APs to start\n");
        return;
    }

    serial_puts("[SMP] Starting Application Processors\n");

    /* Copy trampoline code to physical 0x8000 via kernel virtual mapping */
    uint32_t tramp_size = (uint32_t)(ap_trampoline_end - ap_trampoline_start);
    uint8_t *tramp_dst = (uint8_t *)(AP_TRAMPOLINE_ADDR + KERNEL_VMA);

    /* Map the trampoline physical page into kernel virtual space */
    vmm_map_page(AP_TRAMPOLINE_ADDR + KERNEL_VMA, AP_TRAMPOLINE_ADDR,
                 PAGE_PRESENT | PAGE_WRITE);

    /* Also map the per-CPU parameter page (0x9000) */
    vmm_map_page(AP_PARAM_BASE + KERNEL_VMA, AP_PARAM_BASE,
                 PAGE_PRESENT | PAGE_WRITE);

    memcpy(tramp_dst, ap_trampoline_start, tramp_size);

    /* Get physical address of BSP's page directory */
    uint32_t pd_phys = vmm_get_physical((uint32_t)vmm_get_current_pagedir());
    if (pd_phys == 0) {
        pd_phys = (uint32_t)boot_page_directory - KERNEL_VMA;
    }

    /* Pre-install per-CPU TSS descriptors in the GDT for all APs.
     * This must be done before APs start so the GDT is ready. */
    for (uint32_t i = 1; i < cpu_count; i++) {
        gdt_init_cpu_tss(i, 0);  /* esp0 set later per-AP */
    }

    /*
     * CRITICAL: Identity-map the first 4MB in the page directory.
     * When the AP enables paging, its EIP is still at physical ~0x8028.
     * Without PDE[0] mapping 0-4MB identity, the CPU triple-faults.
     *
     * Disable interrupts while PDE[0] is patched to prevent interrupt
     * handlers from seeing unexpected low-memory mappings.
     */
    uint32_t id_pt_phys = pmm_alloc_frame();
    if (id_pt_phys == 0) {
        serial_puts("[SMP] Failed to allocate identity page table\n");
        return;
    }

    /* Map the identity PT frame into kernel space to fill it */
    uint32_t id_pt_virt = AP_PARAM_BASE + KERNEL_VMA + 0x1000;
    vmm_map_page(id_pt_virt, id_pt_phys, PAGE_PRESENT | PAGE_WRITE);
    uint32_t *id_pt = (uint32_t *)id_pt_virt;
    for (int i = 0; i < 1024; i++) {
        id_pt[i] = (i * 0x1000) | PAGE_PRESENT | PAGE_WRITE;
    }

    /* Disable interrupts while PDE[0] is modified */
    uint32_t eflags;
    __asm__ volatile("pushfl; popl %0; cli" : "=r"(eflags));

    /* Install PDE[0] in the page directory (accessed via recursive mapping) */
    uint32_t *pd = (uint32_t *)0xFFFFF000;  /* Recursive PD address */
    uint32_t saved_pde0 = pd[0];
    pd[0] = id_pt_phys | PAGE_PRESENT | PAGE_WRITE;
    vmm_flush_tlb();

    /* Re-enable interrupts - the identity map is now stable */
    __asm__ volatile("pushl %0; popfl" : : "r"(eflags));

    /* GDT pointer values (shared across all APs) */
    uint16_t gdt_limit;
    uint32_t gdt_base;
    gdt_get_ptr_values(&gdt_limit, &gdt_base);
    uint32_t gdt_base_phys = gdt_base - KERNEL_VMA;

    /* Start each AP one at a time */
    for (uint32_t i = 1; i < cpu_count; i++) {
        per_cpu_t *ap = &cpu_data[i];

        serial_printf("[SMP] Starting AP %d (APIC ID %d)\n", i, ap->apic_id);

        /* Allocate kernel stack for this AP */
        ap->kernel_stack = (uint32_t *)kmalloc(AP_STACK_SIZE);
        if (!ap->kernel_stack) {
            serial_puts("[SMP] Failed to allocate AP stack\n");
            continue;
        }
        ap->kernel_stack_top = (uint32_t)ap->kernel_stack + AP_STACK_SIZE;

        /* Set up this AP's TSS with its kernel stack */
        gdt_init_cpu_tss(i, ap->kernel_stack_top);

        /* Write shared trampoline parameters (code + GDT + PD) */
        uint8_t *base = (uint8_t *)(AP_TRAMPOLINE_ADDR + KERNEL_VMA);
        *(uint32_t *)(base + AP_PAGE_DIR_OFF) = pd_phys;
        *(uint16_t *)(base + AP_GDT_PTR_OFF) = gdt_limit;
        *(uint32_t *)(base + AP_GDT_PTR_OFF + 2) = gdt_base_phys;
        *(uint32_t *)(base + AP_STACK_OFF) = ap->kernel_stack_top;
        *(uint32_t *)(base + AP_ENTRY_OFF) = (uint32_t)ap_entry;
        *(volatile uint32_t *)(base + AP_FLAG_OFF) = 0;

        /* Write per-CPU parameter mailbox */
        uint8_t *param = (uint8_t *)(AP_PARAM_BASE + KERNEL_VMA + i * AP_PARAM_STRIDE);
        *(volatile uint32_t *)(param + PARAM_FLAG_OFF) = 0;
        *(uint32_t *)(param + PARAM_CPU_ID_OFF) = i;

        ap->state = CPU_STATE_STARTING;

        /* Send INIT IPI */
        lapic_send_ipi(ap->apic_id, 0x00004500);
        delay_us(10000);  /* 10ms */

        /* Send SIPI (Startup IPI) - vector = page number of trampoline */
        uint32_t sipi_vector = (AP_TRAMPOLINE_ADDR >> 12) & 0xFF;
        lapic_send_ipi(ap->apic_id, 0x00004600 | sipi_vector);
        delay_us(500);  /* 500us */

        /* Send second SIPI per Intel spec */
        lapic_send_ipi(ap->apic_id, 0x00004600 | sipi_vector);
        delay_us(500);  /* 500us */

        /* Wait for AP to signal it's alive via per-CPU flag */
        volatile uint32_t *flag = (volatile uint32_t *)(param + PARAM_FLAG_OFF);
        uint32_t timeout = 500000;
        while (*flag == 0 && timeout > 0) {
            __asm__ volatile("pause");
            timeout--;
        }

        if (*flag != 0) {
            serial_printf("[SMP] AP %d started successfully\n", i);
        } else {
            serial_printf("[SMP] AP %d failed to start\n", i);
            ap->state = CPU_STATE_OFFLINE;
            kfree(ap->kernel_stack);
            ap->kernel_stack = NULL;
        }
    }

    /* Remove identity mapping - all APs are started */
    __asm__ volatile("pushfl; cli" ::: "memory");
    pd[0] = saved_pde0;
    vmm_flush_tlb();
    __asm__ volatile("popfl" ::: "memory");

    /* Free the identity page table */
    vmm_unmap_page(id_pt_virt);
    pmm_free_frame(id_pt_phys);

    serial_printf("[SMP] %d of %d CPUs online\n", cpu_online_count, cpu_count);
}

/* AP C entry point - called from trampoline after paging is enabled */
void ap_entry(void)
{
    /* Reload GDT with virtual base address (trampoline used physical base) */
    uint16_t gdt_limit;
    uint32_t gdt_base;
    gdt_get_ptr_values(&gdt_limit, &gdt_base);
    struct { uint16_t limit; uint32_t base; } __attribute__((packed)) ap_gdtp;
    ap_gdtp.limit = gdt_limit;
    ap_gdtp.base = gdt_base;
    __asm__ volatile("lgdt %0" : : "m"(ap_gdtp));

    /* Reload segment registers */
    __asm__ volatile(
        "mov $0x10, %%ax\n"
        "mov %%ax, %%ds\n"
        "mov %%ax, %%es\n"
        "mov %%ax, %%fs\n"
        "mov %%ax, %%gs\n"
        "mov %%ax, %%ss\n"
        "ljmp $0x08, $1f\n"
        "1:\n"
        : : : "eax"
    );

    /* Load IDT (shared with BSP) */
    extern void idt_get_ptr_values(uint16_t *limit, uint32_t *base);
    {
        uint16_t idt_limit;
        uint32_t idt_base;
        idt_get_ptr_values(&idt_limit, &idt_base);
        struct { uint16_t limit; uint32_t base; } __attribute__((packed)) ap_idtp;
        ap_idtp.limit = idt_limit;
        ap_idtp.base = idt_base;
        __asm__ volatile("lidt %0" : : "m"(ap_idtp));
    }

    /* Enable this CPU's Local APIC */
    uint32_t lapic_phys = acpi_get_lapic_addr();
    lapic_init(lapic_phys);

    uint32_t my_apic_id = lapic_get_id();
    int my_cpu_id = apic_to_cpu[my_apic_id];

    if (my_cpu_id < 0 || (uint32_t)my_cpu_id >= cpu_count) {
        for (;;) __asm__ volatile("cli; hlt");
    }

    per_cpu_t *me = &cpu_data[my_cpu_id];

    /* Load this CPU's own TSS descriptor (not the BSP's).
     * Each CPU has its own TSS so ring 3->0 transitions use
     * the correct per-CPU kernel stack. */
    uint16_t tss_sel = gdt_get_tss_selector(my_cpu_id);
    tss_flush_selector(tss_sel);

    /* Set this CPU's kernel stack in its own TSS */
    gdt_set_kernel_stack_cpu(my_cpu_id, me->kernel_stack_top);

    /* Enable LAPIC timer on this AP (same frequency as BSP) */
    uint32_t freq = lapic_get_frequency();
    if (freq > 0) {
        lapic_timer_init(freq);
    }

    /* Mark CPU as online */
    me->state = CPU_STATE_ONLINE;

    spinlock_acquire(&smp_lock);
    cpu_online_count++;
    spinlock_release(&smp_lock);

    /* Signal BSP via per-CPU mailbox flag */
    volatile uint32_t *my_flag = (volatile uint32_t *)
        (AP_PARAM_BASE + KERNEL_VMA + my_cpu_id * AP_PARAM_STRIDE + PARAM_FLAG_OFF);
    *my_flag = 1;

    serial_printf("[SMP] AP %d online (APIC ID %d)\n", my_cpu_id, my_apic_id);

    /* Enable interrupts and enter idle loop */
    __asm__ volatile("sti");

    for (;;) {
        __asm__ volatile("hlt");
    }
}

/* IPI functions */
void smp_send_ipi(uint32_t apic_id, uint32_t vector)
{
    lapic_send_ipi(apic_id, vector);
}

void smp_send_ipi_all(uint32_t vector)
{
    for (uint32_t i = 0; i < cpu_count; i++) {
        if (cpu_data[i].state != CPU_STATE_ONLINE) continue;
        if (cpu_data[i].is_bsp && smp_is_bsp()) continue;
        if (cpu_data[i].apic_id == lapic_get_id()) continue;
        lapic_send_ipi(cpu_data[i].apic_id, vector);
    }
}

void smp_send_ipi_self(uint32_t vector)
{
    lapic_send_ipi(lapic_get_id(), vector);
}

void smp_send_reschedule(uint32_t cpu_id)
{
    if (cpu_id >= cpu_count) return;
    if (cpu_data[cpu_id].state != CPU_STATE_ONLINE) return;
    lapic_send_ipi(cpu_data[cpu_id].apic_id, IPI_VECTOR_RESCHED);
}

/* TLB shootdown */
void smp_tlb_shootdown(uint32_t vaddr, uint32_t num_pages)
{
    if (cpu_online_count <= 1) {
        /* Single CPU, just flush locally */
        for (uint32_t i = 0; i < num_pages; i++) {
            __asm__ volatile("invlpg (%0)" : : "r"(vaddr + i * 0x1000) : "memory");
        }
        return;
    }

    uint32_t flags;
    spinlock_irq_save(&tlb_lock, &flags);

    tlb_shootdown_addr = vaddr;
    tlb_shootdown_pages = num_pages;
    atomic_set(&tlb_shootdown_pending, (int32_t)(cpu_online_count - 1));

    /* Flush local TLB */
    for (uint32_t i = 0; i < num_pages; i++) {
        __asm__ volatile("invlpg (%0)" : : "r"(vaddr + i * 0x1000) : "memory");
    }

    /* Ensure all stores to shootdown state are visible before IPI */
    __asm__ volatile("mfence" ::: "memory");

    /* Send TLB IPI to all other CPUs */
    smp_send_ipi_all(IPI_VECTOR_TLB);

    /* Wait for all CPUs to acknowledge */
    uint32_t timeout = 1000000;
    while (atomic_read(&tlb_shootdown_pending) > 0 && timeout > 0) {
        __asm__ volatile("pause");
        timeout--;
    }

    spinlock_irq_restore(&tlb_lock, flags);
}

void smp_tlb_shootdown_all(void)
{
    if (cpu_online_count <= 1) {
        __asm__ volatile("mov %%cr3, %%eax; mov %%eax, %%cr3" ::: "eax", "memory");
        return;
    }

    uint32_t flags;
    spinlock_irq_save(&tlb_lock, &flags);

    tlb_shootdown_addr = 0;
    tlb_shootdown_pages = 0;  /* 0 = flush all */
    atomic_set(&tlb_shootdown_pending, (int32_t)(cpu_online_count - 1));

    /* Flush local TLB */
    __asm__ volatile("mov %%cr3, %%eax; mov %%eax, %%cr3" ::: "eax", "memory");

    /* Ensure all stores to shootdown state are visible before IPI */
    __asm__ volatile("mfence" ::: "memory");

    smp_send_ipi_all(IPI_VECTOR_TLB);

    uint32_t timeout = 1000000;
    while (atomic_read(&tlb_shootdown_pending) > 0 && timeout > 0) {
        __asm__ volatile("pause");
        timeout--;
    }

    spinlock_irq_restore(&tlb_lock, flags);
}

/* IPI handlers */
static void ipi_reschedule_irq(registers_t *regs)
{
    (void)regs;
    /* Will trigger schedule on return from interrupt */
}

static void ipi_tlb_irq(registers_t *regs)
{
    (void)regs;
    if (tlb_shootdown_pages == 0) {
        /* Flush entire TLB */
        __asm__ volatile("mov %%cr3, %%eax; mov %%eax, %%cr3" ::: "eax", "memory");
    } else {
        uint32_t addr = tlb_shootdown_addr;
        for (uint32_t i = 0; i < tlb_shootdown_pages; i++) {
            __asm__ volatile("invlpg (%0)" : : "r"(addr + i * 0x1000) : "memory");
        }
    }

    atomic_dec(&tlb_shootdown_pending);
}

static void ipi_halt_irq(registers_t *regs)
{
    (void)regs;
    per_cpu_t *me = smp_get_current_cpu();
    me->state = CPU_STATE_HALTED;
    /* EOI sent by irq_handler, then we halt */
    __asm__ volatile("cli");
    for (;;) __asm__ volatile("hlt");
}

/* SMP scheduler hooks */
/* Set by GUI/shell before hlt, cleared when processing events */
volatile int cpu_in_idle = 0;

void smp_scheduler_tick(void)
{
    per_cpu_t *me = smp_get_current_cpu();
    me->total_ticks++;

    /* If the CPU was halted waiting for interrupts, count as idle */
    if (cpu_in_idle) {
        me->idle_ticks++;
    } else {
        task_t *cur = task_current();
        if (!cur || (me->idle_task && cur == me->idle_task)) {
            me->idle_ticks++;
        }
    }
}

void smp_schedule(void)
{
    /* Delegate to the main scheduler which is now SMP-aware */
    schedule();
}

void smp_load_balance(void)
{
    /* Delegate to the scheduler's work stealing implementation */
    scheduler_work_steal();
}
