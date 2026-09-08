/* Scheduler 
 * SMP-aware preemptive round-robin scheduler with per-CPU ready queues,
 * CPU affinity, work stealing, and fine-grained per-queue locking.
 */

#include <kernel/scheduler.h>
#include <kernel/kernel.h>
#include <kernel/smp.h>
#include <arch/x86/gdt.h>
#include <mm/pmm.h>
#include <mm/heap.h>
#include <drivers/serial.h>
#include <drivers/pit.h>
#include <apic/lapic.h>
#include <arch/x86/idt.h>
#include <sync/spinlock.h>
#include <security/security.h>
#include <string.h>

#define MAX_TASKS 64
static task_t tasks[MAX_TASKS];
static uint32_t next_tid = 1;
static spinlock_t task_alloc_lock = SPINLOCK_INIT;

static task_t *current_task = NULL;
static task_t *idle_task = NULL;


static task_t *ready_queue_head = NULL;
static task_t *ready_queue_tail = NULL;
static spinlock_t ready_queue_lock = SPINLOCK_INIT;

static volatile int scheduler_lock = 0;
static volatile int scheduler_enabled = 0;


#define WORK_STEAL_INTERVAL 100
static uint32_t steal_counter = 0;

#define DEFAULT_STACK_SIZE  4096

static void idle_task_func(void)
{
    while (1) {
        __asm__ volatile("hlt");
    }
}


static uint32_t pick_cpu_for_task(task_t *task)
{
    
    if (task->cpu_affinity != CPU_AFFINITY_NONE) {
        if (task->cpu_affinity < cpu_count &&
            cpu_data[task->cpu_affinity].state == CPU_STATE_ONLINE) {
            return task->cpu_affinity;
        }
    }

    
    if (task->last_cpu < cpu_count &&
        cpu_data[task->last_cpu].state == CPU_STATE_ONLINE) {
        return task->last_cpu;
    }

    
    uint32_t best_cpu = 0;
    uint32_t min_load = 0xFFFFFFFF;
    for (uint32_t i = 0; i < cpu_count; i++) {
        if (cpu_data[i].state != CPU_STATE_ONLINE) continue;
        if (cpu_data[i].run_queue_len < min_load) {
            min_load = cpu_data[i].run_queue_len;
            best_cpu = i;
        }
    }
    return best_cpu;
}


static void percpu_queue_add(uint32_t cpu_id, task_t *task)
{
    if (cpu_id >= cpu_count) cpu_id = 0;
    per_cpu_t *cpu = &cpu_data[cpu_id];

    task->next = NULL;
    task->state = TASK_STATE_READY;
    task->last_cpu = cpu_id;

    uint32_t flags;
    spinlock_irq_save(&cpu->run_queue_lock, &flags);

    if (cpu->run_queue_tail) {
        cpu->run_queue_tail->next = task;
        cpu->run_queue_tail = task;
    } else {
        cpu->run_queue_head = cpu->run_queue_tail = task;
    }
    cpu->run_queue_len++;

    spinlock_irq_restore(&cpu->run_queue_lock, flags);
}


static task_t *percpu_queue_pop(uint32_t cpu_id)
{
    if (cpu_id >= cpu_count) cpu_id = 0;
    per_cpu_t *cpu = &cpu_data[cpu_id];

    uint32_t flags;
    spinlock_irq_save(&cpu->run_queue_lock, &flags);

    task_t *task = cpu->run_queue_head;
    if (task) {
        cpu->run_queue_head = task->next;
        if (!cpu->run_queue_head) cpu->run_queue_tail = NULL;
        cpu->run_queue_len--;
        task->next = NULL;
    }

    spinlock_irq_restore(&cpu->run_queue_lock, flags);
    return task;
}


static void ready_queue_add(task_t *task)
{
    task->next = NULL;
    task->state = TASK_STATE_READY;

    if (cpu_online_count > 1) {
        
        uint32_t target = pick_cpu_for_task(task);
        percpu_queue_add(target, task);
        return;
    }

    
    uint32_t flags;
    spinlock_irq_save(&ready_queue_lock, &flags);
    if (ready_queue_tail) {
        ready_queue_tail->next = task;
        ready_queue_tail = task;
    } else {
        ready_queue_head = ready_queue_tail = task;
    }
    spinlock_irq_restore(&ready_queue_lock, flags);
}

static task_t *ready_queue_pop(void)
{
    if (cpu_online_count > 1) {
        
        return percpu_queue_pop(smp_get_cpu_id());
    }

    
    uint32_t flags;
    spinlock_irq_save(&ready_queue_lock, &flags);
    task_t *task = ready_queue_head;
    if (task) {
        ready_queue_head = task->next;
        if (!ready_queue_head) ready_queue_tail = NULL;
        task->next = NULL;
    }
    spinlock_irq_restore(&ready_queue_lock, flags);
    return task;
}

static task_t *alloc_task_slot(void)
{
    uint32_t flags;
    spinlock_irq_save(&task_alloc_lock, &flags);
    for (int i = 0; i < MAX_TASKS; i++) {
        if (tasks[i].state == TASK_STATE_UNUSED) {
            tasks[i].state = TASK_STATE_READY; 
            spinlock_irq_restore(&task_alloc_lock, flags);
            return &tasks[i];
        }
    }
    spinlock_irq_restore(&task_alloc_lock, flags);
    return NULL;
}

void scheduler_init(void)
{
    serial_puts("[SCHED] Initializing scheduler\n");
    
    memset(tasks, 0, sizeof(tasks));
    
    task_t *kernel_task = &tasks[0];
    kernel_task->tid = 0;
    kernel_task->pid = 0;
    strcpy(kernel_task->name, "kernel");
    kernel_task->state = TASK_STATE_RUNNING;
    kernel_task->priority = 0;
    kernel_task->base_priority = 0;
    kernel_task->inherited_priority = 0;
    kernel_task->waiting_on = NULL;
    
    kernel_task->kernel_stack = (uint32_t *)kmalloc(DEFAULT_STACK_SIZE);
    kernel_task->kernel_stack_size = DEFAULT_STACK_SIZE;
    kernel_task->esp = 0;
    kernel_task->page_directory = NULL;
    kernel_task->cpu_time = 0;
    kernel_task->cpu_affinity = CPU_AFFINITY_NONE;
    kernel_task->last_cpu = 0;
    kernel_task->stack_canary = __stack_chk_guard;
    kernel_task->next = NULL;
    
    current_task = kernel_task;
    
    idle_task = task_create("idle", idle_task_func, DEFAULT_STACK_SIZE);
    if (idle_task) {
        
        uint32_t flags;
        spinlock_irq_save(&ready_queue_lock, &flags);
        if (ready_queue_head == idle_task) {
            ready_queue_head = idle_task->next;
            if (!ready_queue_head) ready_queue_tail = NULL;
        }
        spinlock_irq_restore(&ready_queue_lock, flags);
        idle_task->state = TASK_STATE_READY;
        idle_task->priority = 255;
        idle_task->cpu_affinity = 0;  
    }
    
    serial_puts("[SCHED] Scheduler initialized\n");
}

task_t *task_create(const char *name, void (*entry)(void), uint32_t stack_size)
{
    task_t *task = alloc_task_slot();
    if (!task) {
        serial_puts("[SCHED] No free task slots\n");
        return NULL;
    }
    
    if (stack_size == 0) {
        stack_size = DEFAULT_STACK_SIZE;
    }
    
    uint32_t *stack = (uint32_t *)kmalloc(stack_size);
    if (!stack) {
        serial_puts("[SCHED] Failed to allocate stack\n");
        task->state = TASK_STATE_UNUSED;
        return NULL;
    }
    
    task->tid = __sync_fetch_and_add(&next_tid, 1);
    task->pid = current_task ? current_task->pid : 0;
    strncpy(task->name, name, 31);
    task->name[31] = '\0';
    task->state = TASK_STATE_READY;
    task->priority = 10;
    task->base_priority = 10;
    task->inherited_priority = 0;
    task->waiting_on = NULL;
    task->kernel_stack = stack;
    task->kernel_stack_size = stack_size;
    task->page_directory = NULL;
    task->cpu_time = 0;
    task->wake_time = 0;
    task->cpu_affinity = CPU_AFFINITY_NONE;
    task->last_cpu = smp_get_cpu_id();
    task->stack_canary = __stack_chk_guard ^ task->tid;
    task->next = NULL;
    
    uint32_t *sp = (uint32_t *)((uint32_t)stack + stack_size);
    
    *(--sp) = (uint32_t)task_exit;
    
    *(--sp) = (uint32_t)entry;
    *(--sp) = 0;  
    *(--sp) = 0;  
    *(--sp) = 0;  
    *(--sp) = 0;  
    
    task->esp = (uint32_t)sp;
    
    ready_queue_add(task);
    
    serial_puts("[SCHED] Created task: ");
    serial_puts(name);
    serial_puts("\n");
    
    return task;
}

task_t *task_current(void)
{
    return current_task;
}

void task_set_current(task_t *task)
{
    current_task = task;
}

void schedule(void)
{
    if (!scheduler_enabled || scheduler_lock) {
        return;
    }
    
    schedule_force();
}

void schedule_force(void)
{
    if (scheduler_lock) {
        return;
    }
    
    task_t *next = ready_queue_pop();
    
    if (!next) {
        return;
    }
    
    if (next == current_task) {
        return;  
    }
    
    task_t *prev = current_task;
    
    if (prev && prev->state == TASK_STATE_RUNNING && prev != idle_task) {
        ready_queue_add(prev);
    }
    
    current_task = next;
    next->state = TASK_STATE_RUNNING;
    next->last_cpu = smp_get_cpu_id();
    
    if (next->kernel_stack) {
        uint32_t stack_top = (uint32_t)next->kernel_stack + next->kernel_stack_size;
        uint32_t my_cpu = smp_get_cpu_id();
        gdt_set_kernel_stack_cpu(my_cpu, stack_top);
    }
    
    if (prev) {
        context_switch(&prev->esp, next->esp);
    }
}

void scheduler_tick(void)
{
    if (!scheduler_enabled || !current_task) {
        return;
    }
    
    current_task->cpu_time++;

    /* Ring-3 process tasks are never scheduled by the queue scheduler. They
     * are preempted directly by the timer ISR (user process path) which parks
     * them and hands the CPU to the kernel driver loop. */
    if (current_task->is_user) {
        return;
    }
    
    smp_scheduler_tick();
    
    uint64_t now;
    if (idt_is_apic_mode()) {
        now = lapic_get_uptime_ms();
    } else {
        now = pit_get_uptime_ms();
    }
    
    
    if (smp_is_bsp()) {
        for (int i = 0; i < MAX_TASKS; i++) {
            if (tasks[i].state == TASK_STATE_SLEEPING) {
                if (now >= tasks[i].wake_time) {
                    ready_queue_add(&tasks[i]);
                }
            }
        }
    }
    
    
    if (cpu_online_count > 1) {
        steal_counter++;
        if (steal_counter >= WORK_STEAL_INTERVAL) {
            steal_counter = 0;
            scheduler_work_steal();
        }
    }
    
    
    if (current_task && current_task->tid != 0) {
        if (ready_queue_head) {
            schedule();
        } else if (cpu_online_count > 1) {
            uint32_t my_cpu = smp_get_cpu_id();
            if (cpu_data[my_cpu].run_queue_len > 0) {
                schedule();
            }
        }
    }
}

void task_block(uint8_t reason)
{
    if (!current_task) return;
    
    current_task->state = TASK_STATE_BLOCKED;
    current_task->block_reason = reason;
    schedule_force(); 
}

void task_unblock(task_t *task)
{
    if (!task || task->state != TASK_STATE_BLOCKED) return;
    
    task->block_reason = BLOCK_REASON_NONE;
    ready_queue_add(task);
}

void task_sleep(uint32_t ms)
{
    if (!current_task) return;
    
    uint64_t now;
    if (idt_is_apic_mode()) {
        now = lapic_get_uptime_ms();
    } else {
        now = pit_get_uptime_ms();
    }
    
    current_task->wake_time = now + ms;
    current_task->state = TASK_STATE_SLEEPING;
    schedule();
}

void scheduler_enable(void)
{
    scheduler_enabled = 1;
    serial_puts("[SCHED] Scheduler enabled\n");
}

void scheduler_disable(void)
{
    scheduler_enabled = 0;
}

void task_exit(int status)
{
    (void)status;
    
    if (!current_task) return;
    
    serial_puts("[SCHED] Task exiting: ");
    serial_puts(current_task->name);
    serial_puts("\n");
    
    if (current_task->kernel_stack) {
        kfree(current_task->kernel_stack);
    }
    
    current_task->state = TASK_STATE_ZOMBIE;
    schedule_force();
    
    while (1) {
        __asm__ volatile("hlt");
    }
}

void task_set_priority(task_t *task, uint8_t priority)
{
    if (!task) return;
    task->base_priority = priority;
    task->priority = (task->inherited_priority > 0 && task->inherited_priority < priority) 
                     ? task->inherited_priority : priority;
}

uint8_t task_get_effective_priority(task_t *task)
{
    if (!task) return 255;
    return task->priority;
}

void task_boost_priority(task_t *task, uint8_t priority)
{
    if (!task) return;
    
    if (task->inherited_priority == 0 || priority < task->inherited_priority) {
        task->inherited_priority = priority;
    }
    
    if (priority < task->priority) {
        task->priority = priority;
    }
}

void task_restore_priority(task_t *task)
{
    if (!task) return;
    
    task->inherited_priority = 0;
    task->priority = task->base_priority;
}

int scheduler_get_task_count(void)
{
    int count = 0;
    for (int i = 0; i < MAX_TASKS; i++) {
        if (tasks[i].state != TASK_STATE_UNUSED && tasks[i].tid != 0) {
            count++;
        }
    }
    return count;
}


void task_set_affinity(task_t *task, uint32_t cpu_id)
{
    if (!task) return;
    if (cpu_id >= cpu_count && cpu_id != CPU_AFFINITY_NONE) return;
    task->cpu_affinity = cpu_id;
}

uint32_t task_get_affinity(task_t *task)
{
    if (!task) return CPU_AFFINITY_NONE;
    return task->cpu_affinity;
}

void task_clear_affinity(task_t *task)
{
    if (!task) return;
    task->cpu_affinity = CPU_AFFINITY_NONE;
}


void scheduler_enqueue_cpu(task_t *task, uint32_t cpu_id)
{
    if (!task) return;
    if (cpu_id >= cpu_count) cpu_id = 0;
    percpu_queue_add(cpu_id, task);
}


task_t *scheduler_get_tasks(int *max_tasks)
{
    if (max_tasks) *max_tasks = MAX_TASKS;
    return tasks;
}

void scheduler_work_steal(void)
{
    if (cpu_online_count <= 1) return;

    uint32_t my_cpu = smp_get_cpu_id();
    per_cpu_t *me = &cpu_data[my_cpu];

    
    if (me->run_queue_len > 0) return;

    
    uint32_t busiest = my_cpu;
    uint32_t max_len = 0;
    for (uint32_t i = 0; i < cpu_count; i++) {
        if (i == my_cpu) continue;
        if (cpu_data[i].state != CPU_STATE_ONLINE) continue;
        if (cpu_data[i].run_queue_len > max_len) {
            max_len = cpu_data[i].run_queue_len;
            busiest = i;
        }
    }

    
    if (max_len < 2 || busiest == my_cpu) return;

    
    per_cpu_t *src = &cpu_data[busiest];

    uint32_t flags;
    spinlock_irq_save(&src->run_queue_lock, &flags);

    task_t *task = src->run_queue_head;

    
    task_t *prev_task = NULL;
    while (task) {
        if (task->cpu_affinity == CPU_AFFINITY_NONE ||
            task->cpu_affinity == my_cpu) {
            break;  
        }
        prev_task = task;
        task = task->next;
    }

    if (task) {
        
        if (prev_task) {
            prev_task->next = task->next;
        } else {
            src->run_queue_head = task->next;
        }
        if (src->run_queue_tail == task) {
            src->run_queue_tail = prev_task;
        }
        src->run_queue_len--;
        task->next = NULL;
    }

    spinlock_irq_restore(&src->run_queue_lock, flags);

    if (task) {
        
        percpu_queue_add(my_cpu, task);
    }
}

/* Allocate a scheduler task that represents a ring-3 process. It is never
 * queued: it becomes the current task while the process runs, and is parked
 * and resumed via its own kernel-stack epilogue frame. */
task_t *task_alloc_user_slot(const char *name, uint32_t pid)
{
    task_t *task = alloc_task_slot();
    if (!task) {
        serial_puts("[SCHED] No free task slots for user process\n");
        return NULL;
    }
    task->tid = __sync_fetch_and_add(&next_tid, 1);
    task->pid = pid;
    strncpy(task->name, name, 31);
    task->name[31] = '\0';
    task->state = TASK_STATE_RUNNING;
    task->priority = 10;
    task->base_priority = 10;
    task->inherited_priority = 0;
    task->waiting_on = NULL;
    task->kernel_stack = NULL;
    task->kernel_stack_size = 0;
    task->esp = 0;
    task->page_directory = NULL;
    task->cpu_time = 0;
    task->wake_time = 0;
    task->cpu_affinity = CPU_AFFINITY_NONE;
    task->last_cpu = smp_get_cpu_id();
    task->stack_canary = __stack_chk_guard ^ task->tid;
    task->is_user = 1;
    task->next = NULL;
    return task;
}

void task_free_user_slot(task_t *task)
{
    if (!task) return;
    task->state = TASK_STATE_UNUSED;
}

task_t *task_primary(void)
{
    return &tasks[0];
}
