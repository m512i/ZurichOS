/* SMP (Symmetric Multi-Processing) Support
 * Per-CPU structures, AP startup, IPI, TLB shootdown
 */

#ifndef _KERNEL_SMP_H
#define _KERNEL_SMP_H

#include <stdint.h>
#include <sync/spinlock.h>

#define MAX_CPUS            16
#define AP_TRAMPOLINE_ADDR  0x8000      /* Physical address for AP trampoline code */
#define AP_STACK_SIZE       8192        /* 8KB stack per AP */

/* IPI vector numbers */
#define IPI_VECTOR_RESCHED  0xF0        /* Reschedule IPI */
#define IPI_VECTOR_TLB      0xF1        /* TLB shootdown IPI */
#define IPI_VECTOR_HALT     0xF2        /* Halt IPI */
#define IPI_VECTOR_CALL     0xF3        /* Function call IPI */

/* CPU states */
#define CPU_STATE_OFFLINE   0
#define CPU_STATE_STARTING  1
#define CPU_STATE_ONLINE    2
#define CPU_STATE_HALTED    3

/* Per-CPU data structure */
typedef struct per_cpu {
    uint32_t cpu_id;                    /* Logical CPU index (0 = BSP) */
    uint32_t apic_id;                   /* Local APIC ID */
    uint8_t  state;                     /* CPU_STATE_* */
    uint8_t  is_bsp;                    /* 1 if this is the BSP */

    /* Per-CPU scheduler state */
    struct task *current_task;          /* Currently running task */
    struct task *idle_task;             /* This CPU's idle task */
    struct task *run_queue_head;        /* Per-CPU ready queue head */
    struct task *run_queue_tail;        /* Per-CPU ready queue tail */
    uint32_t    run_queue_len;          /* Number of tasks in queue */
    spinlock_t  run_queue_lock;         /* Lock for this CPU's queue */

    /* Per-CPU stack */
    uint32_t *kernel_stack;             /* AP kernel stack base */
    uint32_t kernel_stack_top;          /* Top of kernel stack */

    /* Statistics */
    uint64_t total_ticks;               /* Total timer ticks on this CPU */
    uint64_t idle_ticks;                /* Ticks spent in idle */
} per_cpu_t;

/* CPU topology info discovered from MADT */
typedef struct cpu_info {
    uint8_t  apic_id;
    uint8_t  processor_id;
    uint8_t  enabled;
    uint8_t  is_bsp;
} cpu_info_t;

/* Global SMP state */
extern per_cpu_t    cpu_data[MAX_CPUS];
extern uint32_t     cpu_count;          /* Total CPUs discovered */
extern uint32_t     cpu_online_count;   /* CPUs currently online */
extern uint32_t     bsp_apic_id;        /* BSP's APIC ID */

/* SMP initialization */
void smp_init(void);                    /* Discover CPUs, prepare structures */
void smp_start_aps(void);              /* Send INIT/SIPI to wake APs */
void ap_entry(void);                    /* C entry point for APs */

/* Per-CPU access */
per_cpu_t *smp_get_current_cpu(void);   /* Get current CPU's per_cpu_t */
uint32_t   smp_get_cpu_id(void);        /* Get current CPU's logical ID */
int        smp_is_bsp(void);            /* Is this the BSP? */

/* IPI functions */
void smp_send_ipi(uint32_t apic_id, uint32_t vector);
void smp_send_ipi_all(uint32_t vector);         /* Send to all except self */
void smp_send_ipi_self(uint32_t vector);
void smp_send_reschedule(uint32_t cpu_id);

/* TLB shootdown */
void smp_tlb_shootdown(uint32_t vaddr, uint32_t num_pages);
void smp_tlb_shootdown_all(void);

/* IPI handlers (registered in IDT) */
void ipi_reschedule_handler(void);
void ipi_tlb_handler(void);
void ipi_halt_handler(void);

/* SMP-aware scheduler hooks */
void smp_scheduler_tick(void);
void smp_schedule(void);
void smp_load_balance(void);

/* CPU info query */
uint32_t smp_get_cpu_count(void);
uint32_t smp_get_online_count(void);
per_cpu_t *smp_get_cpu(uint32_t cpu_id);

#endif
