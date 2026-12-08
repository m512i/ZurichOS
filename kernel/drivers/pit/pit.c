/* PIT Driver
 * Provides system timing and uptime tracking
 * Falls back to PIT when APIC is not available
 */

#include <drivers/pit.h>
#include <drivers/ac97.h>
#include <drivers/mouse.h>
#include <arch/x86/idt.h>
#include <kernel/kernel.h>
#include <kernel/scheduler.h>
#include <kernel/smp.h>
#include <apic/lapic.h>

static volatile uint64_t pit_ticks = 0;
static uint32_t pit_freq = 0;

/* User-mode preemption hook. Fires only when the timer interrupted a ring-3
 * process (CS == 0x3B), i.e. on the process's own kernel stack with a clean
 * ISR epilogue frame. Sends the EOI here because user_process_tick_preempt
 * iret's to the kernel driver loop and irq_handler's epilogue never runs i guess bro */
static void maybe_preempt_user(registers_t *regs)
{
    task_t *ct = task_current();
    if (!ct || !ct->is_user) return;
    if (regs->cs != 0x3B) return;

    if (idt_is_apic_mode()) {
        lapic_eoi();
    } else {
        outb(0x20, 0x20);
    }

    user_process_tick_preempt((uint32_t)regs + 4);

    cli();
    for (;;) {
        __asm__ volatile("hlt");
    }
}

static void pit_handler(registers_t *regs)
{
    pit_ticks++;
    ac97_tick();
    mouse_tick();
    smp_scheduler_tick();
    scheduler_tick();
    maybe_preempt_user(regs);
}

static void lapic_timer_irq_handler(registers_t *regs)
{
    if (!smp_is_bsp()) {
        per_cpu_t *me = smp_get_current_cpu();
        me->total_ticks++;
        me->idle_ticks++;
        return;             /* irq_handler() sends the LAPIC EOI */
    }

    pit_ticks++;
    ac97_tick();
    lapic_timer_handler();
    mouse_tick();
    smp_scheduler_tick();
    scheduler_tick();
    maybe_preempt_user(regs);
}

void pit_init(uint32_t frequency)
{
    uint32_t divisor = PIT_FREQUENCY / frequency;

    if (divisor < 1) divisor = 1;
    if (divisor > 65535) divisor = 65535;

    pit_freq = PIT_FREQUENCY / divisor;

    register_interrupt_handler(32, pit_handler);

    outb(PIT_COMMAND, PIT_CMD_CHANNEL0 | PIT_CMD_LOHIBYTE | PIT_CMD_MODE3 | PIT_CMD_BINARY);
    outb(PIT_CHANNEL0, (uint8_t)(divisor & 0xFF));
    outb(PIT_CHANNEL0, (uint8_t)((divisor >> 8) & 0xFF));

    pit_ticks = 0;
}

void pit_use_lapic_timer(void)
{
    register_interrupt_handler(32, lapic_timer_irq_handler);
}

uint64_t pit_get_ticks(void)
{
    return pit_ticks;
}

uint64_t pit_get_uptime_ms(void)
{
    if (pit_freq == 0) return 0;
    return (pit_ticks * 1000) / pit_freq;
}

uint32_t pit_get_uptime_sec(void)
{
    if (pit_freq == 0) return 0;
    return (uint32_t)(pit_ticks / pit_freq);
}

uint32_t pit_get_frequency(void)
{
    return pit_freq;
}

extern volatile int cpu_in_idle;

void pit_sleep_ms(uint32_t ms)
{
    if (pit_freq == 0) return;

    uint64_t target = pit_ticks + ((uint64_t)ms * pit_freq) / 1000;
    uint32_t flags;
    __asm__ volatile("pushfl; popl %0; sti" : "=r"(flags));

    cpu_in_idle = 1;
    while (pit_ticks < target) {
        __asm__ volatile("hlt");
    }
    cpu_in_idle = 0;

    __asm__ volatile("pushl %0; popfl" : : "r"(flags) : "memory");
}
