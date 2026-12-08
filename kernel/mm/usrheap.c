/* Usermode heap (brk)
 * Grows the break upward from the highest mapped ELF segment,
 * mapping RW|USER pages so Ring 3 malloc() has real memory.
 */

#include <mm/usrheap.h>
#include <mm/vmm.h>
#include <mm/pmm.h>
#include <kernel/process.h>
#include <drivers/serial.h>

#define USRHEAP_FLAGS   (PAGE_PRESENT | PAGE_WRITE | PAGE_USER)
#define USRHEAP_MAX     0xBFF00000
#define USRHEAP_LOW     0x08000000

static uint32_t kernel_break = 0;

static uint32_t *usr_break_slot(void)
{
    process_t *p = process_current();
    if (p && p->pid > 1)
        return &p->usr_break;
    return &kernel_break;
}

void usrheap_raise(uint32_t top)
{
    uint32_t *brk = usr_break_slot();
    if (top > *brk) {
        *brk = (top + 0xFFF) & ~0xFFF;
    }
}

uint32_t usrheap_current(void)
{
    return *usr_break_slot();
}

int32_t usrheap_brk(uint32_t addr)
{
    uint32_t *brk = usr_break_slot();

    if (addr == 0) {
        return (int32_t)*brk;
    }

    if (*brk == 0) {
        return -1;
    }

    uint32_t new_break = (addr + 0xFFF) & ~0xFFF;

    if (new_break < 0x08000000 || new_break >= USRHEAP_MAX) {
        return -1;
    }

    if (new_break <= *brk) {
        return (int32_t)*brk;
    }

    for (uint32_t page = *brk; page < new_break; page += 0x1000) {
        if (vmm_is_mapped(page)) {
            continue;
        }

        uint32_t phys = pmm_alloc_frame();
        if (!phys) {
            serial_puts("[USRHEAP] Out of memory for brk\n");
            return -1;
        }

        vmm_map_page(page, phys, USRHEAP_FLAGS);
    }

    *brk = new_break;
    return (int32_t)*brk;
}
