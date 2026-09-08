#ifndef _KERNEL_SCHEDULER_H
#define _KERNEL_SCHEDULER_H

#include <stdint.h>

typedef struct cpu_context {
    uint32_t edi;
    uint32_t esi;
    uint32_t ebx;
    uint32_t ebp;
    uint32_t eip;
} cpu_context_t;

struct mutex;

#define CPU_AFFINITY_NONE   0xFFFFFFFF

typedef struct task {
    uint32_t tid;
    uint32_t pid;
    char name[32];

    uint8_t state;
    uint8_t priority;
    uint8_t base_priority;
    uint8_t inherited_priority;
    uint8_t block_reason;

    struct mutex *waiting_on;

    uint32_t *kernel_stack;
    uint32_t kernel_stack_size;
    uint32_t esp;

    uint32_t *page_directory;

    uint64_t cpu_time;
    uint64_t wake_time;

    uint32_t cpu_affinity;
    uint32_t last_cpu;

    uint32_t stack_canary;

    /* Set for tasks representing a ring-3 process. Such tasks are never put
     * in the ready queues: they are preempted by the timer ISR (user path)
     * and their saved esp points at an ISR-style epilogue frame on the
     * process's own kernel stack. */
    uint8_t is_user;

    struct task *next;
} task_t;

#define BLOCK_REASON_NONE       0
#define BLOCK_REASON_MUTEX      1
#define BLOCK_REASON_SEMAPHORE  2
#define BLOCK_REASON_CONDVAR    3
#define BLOCK_REASON_IO         4
#define BLOCK_REASON_WAITQUEUE  5

#define TASK_STATE_UNUSED   0
#define TASK_STATE_RUNNING  1
#define TASK_STATE_READY    2
#define TASK_STATE_BLOCKED  3
#define TASK_STATE_SLEEPING 4
#define TASK_STATE_ZOMBIE   5

void scheduler_init(void);
void scheduler_enable(void);
void scheduler_disable(void);

task_t *task_create(const char *name, void (*entry)(void), uint32_t stack_size);
task_t *task_current(void);
void task_set_current(task_t *task);

void schedule(void);
void schedule_force(void);
void scheduler_tick(void);

void task_block(uint8_t reason);
void task_unblock(task_t *task);
void task_sleep(uint32_t ms);
void task_exit(int status);
void task_set_priority(task_t *task, uint8_t priority);
uint8_t task_get_effective_priority(task_t *task);
void task_boost_priority(task_t *task, uint8_t priority);
void task_restore_priority(task_t *task);
int scheduler_get_task_count(void);
task_t *scheduler_get_tasks(int *max_tasks);
extern void context_switch(uint32_t *old_esp, uint32_t new_esp);

void task_set_affinity(task_t *task, uint32_t cpu_id);
uint32_t task_get_affinity(task_t *task);
void task_clear_affinity(task_t *task);

void scheduler_enqueue_cpu(task_t *task, uint32_t cpu_id);
void scheduler_work_steal(void);

task_t *task_alloc_user_slot(const char *name, uint32_t pid);
void task_free_user_slot(task_t *task);
task_t *task_primary(void);

extern uint32_t g_kernel_park_base;
extern uint32_t g_user_frame_base;
extern void user_task_enter(void);
extern void user_resume_kernel(void);
void user_process_tick_preempt(uint32_t frame_base);
void user_sched_slice(void);

#endif
