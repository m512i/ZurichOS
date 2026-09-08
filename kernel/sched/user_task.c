/* User-mode task switching glue.
 *
 * Ring-3 processes run as scheduler tasks with is_user=1. They are never put
 * in a ready queue: while one runs, it IS the current task on the BSP, and
 * every timer tick interrupts it on its own kernel stack (TSS ESP0), leaving
 * an ISR-style epilogue frame. The timer handler calls
 * user_process_tick_preempt() with the frame base; we park the process there
 * and hand the CPU to the parked kernel driver loop (tid0), which runs a
 * small kernel slice and then re-enters the process exactly where it left
 * off via usertask.asm.
 *
 * Phase 1: the kernel slice is a no-op. Phase 2: it pumps the window
 * compositor / DE from tid0 while the Ring-3 process is parked.
 */

#include <kernel/scheduler.h>
#include <drivers/serial.h>

/* Parked kernel driver-loop frame base (written by user_task_enter) and the
 * ring-3 process frame base to resume into (read by user_task_enter). */
uint32_t g_kernel_park_base = 0;
uint32_t g_user_frame_base = 0;

static volatile uint32_t user_preempt_count = 0;
static volatile uint32_t user_slice_count = 0;

/* Called from the timer ISR chain when current_task is a ring-3 process and
 * the interrupted CS was the user code segment (0x3B). frame_base is the
 * address of the ISR's edi slot (== registers_t + 4 == the pusha base).
 *
 * The caller (pit.c) has already sent the LAPIC/PIC EOI because this
 * function never returns to irq_handler's epilogue. */
void user_process_tick_preempt(uint32_t frame_base)
{
    task_t *ct = task_current();
    if (!ct || !ct->is_user) {
        return;
    }

    ct->esp = frame_base;
    g_user_frame_base = frame_base;

    user_preempt_count++;
    if ((user_preempt_count % 100) == 1) {
        serial_printf("[USER] preempted %u times\n", user_preempt_count);
    }

    user_resume_kernel();

    /* unreachable: user_resume_kernel iret'd to the kernel driver loop */
    for (;;) {
        __asm__ volatile("hlt");
    }
}

/* Runs on tid0 between user process slices. Kept very short; must not block. */
void user_sched_slice(void)
{
    user_slice_count++;

    /* Phase 2: kernel-driven compositor. Each preemption parks the Ring-3
     * process and hands the CPU to this slice, so run the desktop compose
     * tick here: input routing, notifications, animations, the clock, and
     * repaint+flip all keep working at the PIT cadence while the user
     * process runs — even one that never calls a pump syscall (Doom).
     * gui_composer_tick() is throttled to once per PIT tick and only runs
     * while the WM is active, so a plain console process is untouched. */
    extern int syscall_gui_is_wm_active(void);
    if (syscall_gui_is_wm_active()) {
        extern int gui_composer_tick(void);
        (void)gui_composer_tick();
    }

    if ((user_slice_count % 250) == 0) {
        serial_printf("[USER] kernel slice #%u\n", user_slice_count);
    }
}