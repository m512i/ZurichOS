/* Kernel Heap Allocator
 * Simple first-fit allocator for kernel memory
 */

#include <kernel/kernel.h>
#include <mm/heap.h>
#include <mm/vmm.h>
#include <mm/pmm.h>

/* Interrupt-safe spinlock for heap protection (SMP + ISR safe).
 * Saves/restores EFLAGS so nested interrupt state is preserved.
 * The saved_flags field is only accessed by the lock holder. */
static volatile uint32_t heap_lock = 0;
static uint32_t heap_saved_flags = 0;

static inline void heap_spin_lock(void)
{
    uint32_t flags;
    __asm__ volatile("pushfl; popl %0; cli" : "=r"(flags) :: "memory");
    while (1) {
        uint32_t old = 1;
        __asm__ volatile("xchgl %0, %1" : "+r"(old), "+m"(heap_lock) :: "memory");
        if (old == 0) break;
        __asm__ volatile("pause" ::: "memory");
    }
    heap_saved_flags = flags;
}

static inline void heap_spin_unlock(void)
{
    uint32_t flags = heap_saved_flags;
    __asm__ volatile("" ::: "memory");
    heap_lock = 0;
    if (flags & 0x200)
        __asm__ volatile("sti" ::: "memory");
}

typedef struct heap_block {
    uint32_t size;
    uint32_t user_size;
    uint32_t magic;
    struct heap_block *next;
    struct heap_block *prev;
    uint8_t free;
} heap_block_t;

#define HEAP_MAGIC      0xDEADBEEF
#define HEAP_GUARD      0xCAFEBABE
#define HEAP_MIN_SIZE   16
#define HEADER_SIZE     sizeof(heap_block_t)
#define GUARD_SIZE      sizeof(uint32_t)

static uint32_t total_allocations = 0;
static uint32_t total_frees = 0;
static uint32_t current_allocations = 0;
static uint32_t bytes_allocated = 0;
static uint32_t peak_allocations = 0;
static uint32_t peak_bytes = 0;

/* Heap state */
static uint32_t heap_start = 0;
static uint32_t heap_end = 0;
static uint32_t heap_max = 0;
static heap_block_t *free_list = NULL;

static int heap_ptr_valid(heap_block_t *b)
{
    uint32_t a = (uint32_t)b;
    return a >= heap_start && a < heap_end && (a & 0x7) == 0;
}

void heap_init(uint32_t start, uint32_t size)
{
    heap_start = ALIGN_UP(start, 16);
    heap_end = heap_start;
    heap_max = heap_start + size;
    free_list = NULL;

    /* Map the whole kernel heap once, in the boot page directory.  Every
     * per-process directory copies the kernel PDEs, so the heap stays valid
     * no matter which process's CR3 is active.  Expanding lazily while a
     * user process was current used to map new heap pages into that process
     * only, then fault when the kernel switched back to another directory. */
    for (uint32_t addr = ALIGN_DOWN(heap_start, PAGE_SIZE);
         addr < heap_max; addr += PAGE_SIZE) {
        if (vmm_is_mapped(addr)) continue;
        uint32_t phys = pmm_alloc_frame();
        if (!phys) {
            heap_max = addr;
            break;
        }
        vmm_map_page(addr, phys, PAGE_KERNEL);
    }
}

static int heap_expand(uint32_t size)
{
    uint32_t new_end = ALIGN_UP(heap_end + size, PAGE_SIZE);

    if (new_end > heap_max) {
        return -1;
    }

    for (uint32_t addr = heap_end; addr < new_end; addr += PAGE_SIZE) {
        if (vmm_is_mapped(addr)) continue;
        uint32_t phys = pmm_alloc_frame();
        if (!phys) {
            return -1;
        }
        vmm_map_page(addr, phys, PAGE_KERNEL);
    }

    heap_end = new_end;
    return 0;
}

static void set_guard(void *ptr, uint32_t user_size)
{
    uint32_t *guard = (uint32_t *)((uint8_t *)ptr + user_size);
    *guard = HEAP_GUARD;
}

static int check_guard(void *ptr, uint32_t user_size)
{
    uint32_t *guard = (uint32_t *)((uint8_t *)ptr + user_size);
    return *guard == HEAP_GUARD;
}

void *kmalloc(uint32_t size)
{
    if (size == 0) {
        return NULL;
    }

    heap_spin_lock();

    uint32_t user_size = size;
    size = ALIGN_UP(size + GUARD_SIZE, 16);
    if (size < HEAP_MIN_SIZE) {
        size = HEAP_MIN_SIZE;
    }

    heap_block_t *block = free_list;
    while (block) {
        if (!heap_ptr_valid(block) || block->magic != HEAP_MAGIC) {
            extern void serial_puts(const char *);
            serial_puts("[HEAP] Corrupt free list, rebuilding\n");
            free_list = NULL;
            break;
        }
        if (block->next && !heap_ptr_valid(block->next)) {
            extern void serial_puts(const char *);
            serial_puts("[HEAP] Corrupt next pointer, truncating list\n");
            block->next = NULL;
        }
        if (block->free && block->size >= size) {
            if (block->size >= size + HEADER_SIZE + HEAP_MIN_SIZE) {
                heap_block_t *new_block = (heap_block_t *)((uint8_t *)block + HEADER_SIZE + size);
                new_block->size = block->size - size - HEADER_SIZE;
                new_block->magic = HEAP_MAGIC;
                new_block->free = 1;
                new_block->next = block->next;
                new_block->prev = block;

                if (block->next) {
                    block->next->prev = new_block;
                }
                block->next = new_block;
                block->size = size;
            }

            block->free = 0;
            block->user_size = user_size;
            void *ptr = (void *)((uint8_t *)block + HEADER_SIZE);
            set_guard(ptr, user_size);

            total_allocations++;
            current_allocations++;
            bytes_allocated += user_size;
            if (current_allocations > peak_allocations) peak_allocations = current_allocations;
            if (bytes_allocated > peak_bytes) peak_bytes = bytes_allocated;

            heap_spin_unlock();
            return ptr;
        }
        block = block->next;
    }

    uint32_t needed = HEADER_SIZE + size;
    uint32_t old_end = heap_end;
    if (heap_expand(needed) != 0) {
        heap_spin_unlock();
        return NULL;
    }

    block = (heap_block_t *)old_end;
    block->size = size;
    block->user_size = user_size;
    block->magic = HEAP_MAGIC;
    block->free = 0;
    block->next = NULL;
    block->prev = NULL;

    if (free_list == NULL) {
        free_list = block;
    } else {
        heap_block_t *last = free_list;
        while (last->next) {
            if (!heap_ptr_valid(last->next)) {
                last->next = NULL;
                break;
            }
            last = last->next;
        }
        last->next = block;
        block->prev = last;
    }

    void *ptr = (void *)((uint8_t *)block + HEADER_SIZE);
    set_guard(ptr, user_size);

    total_allocations++;
    current_allocations++;
    bytes_allocated += user_size;
    if (current_allocations > peak_allocations) peak_allocations = current_allocations;
    if (bytes_allocated > peak_bytes) peak_bytes = bytes_allocated;

    heap_spin_unlock();
    return ptr;
}

void *kmalloc_aligned(uint32_t size, uint32_t alignment)
{
    uint32_t total = size + alignment + sizeof(void *);
    void *ptr = kmalloc(total);
    if (!ptr) {
        return NULL;
    }

    uintptr_t addr = (uintptr_t)ptr + sizeof(void *);
    uintptr_t aligned = ALIGN_UP(addr, alignment);

    ((void **)aligned)[-1] = ptr;

    return (void *)aligned;
}

int heap_check_overflow(void *ptr)
{
    if (!ptr) return 0;

    heap_block_t *block = (heap_block_t *)((uint8_t *)ptr - HEADER_SIZE);
    if (block->magic != HEAP_MAGIC) return 0;

    return check_guard(ptr, block->user_size);
}

void kfree(void *ptr)
{
    if (!ptr) {
        return;
    }

    heap_spin_lock();

    heap_block_t *block = (heap_block_t *)((uint8_t *)ptr - HEADER_SIZE);

    if (!heap_ptr_valid(block) || block->magic != HEAP_MAGIC) {
        heap_spin_unlock();
        return;
    }

    if (block->next && !heap_ptr_valid(block->next))
        block->next = NULL;
    if (block->prev && !heap_ptr_valid(block->prev))
        block->prev = NULL;

    if (!check_guard(ptr, block->user_size)) {
        extern void serial_puts(const char *);
        serial_puts("[HEAP] WARNING: Buffer overflow detected on free!\n");
    }

    total_frees++;
    current_allocations--;
    bytes_allocated -= block->user_size;

    block->free = 1;

    if (block->next && block->next->free) {
        block->size += HEADER_SIZE + block->next->size;
        block->next = block->next->next;
        if (block->next) {
            block->next->prev = block;
        }
    }

    if (block->prev && block->prev->free) {
        block->prev->size += HEADER_SIZE + block->size;
        block->prev->next = block->next;
        if (block->next) {
            block->next->prev = block->prev;
        }
    }

    heap_spin_unlock();
}

void kfree_aligned(void *ptr)
{
    if (!ptr) {
        return;
    }

    void *original = ((void **)ptr)[-1];
    kfree(original);
}

void heap_get_stats(uint32_t *allocs, uint32_t *frees, uint32_t *current,
                    uint32_t *bytes, uint32_t *peak_allocs, uint32_t *peak_b)
{
    if (allocs) *allocs = total_allocations;
    if (frees) *frees = total_frees;
    if (current) *current = current_allocations;
    if (bytes) *bytes = bytes_allocated;
    if (peak_allocs) *peak_allocs = peak_allocations;
    if (peak_b) *peak_b = peak_bytes;
}

int heap_check_leaks(void)
{
    return (total_allocations != total_frees) ? (total_allocations - total_frees) : 0;
}

int heap_validate(void)
{
    extern void serial_puts(const char *);
    heap_block_t *block = free_list;
    int count = 0;

    if (!block) {
        serial_puts("[HEAP] OK (empty)\n");
        return 0;
    }

    while (block) {
        if ((uint32_t)block < 0xC0000000 || (uint32_t)block > 0xD2000000) {
            serial_puts("[HEAP] CORRUPT: block ptr=0x");
            goto print_addr;
        }
        if (block->magic != HEAP_MAGIC) {
            serial_puts("[HEAP] CORRUPT: bad magic at 0x");
            {
                uint32_t addr = (uint32_t)block;
                char hx[9];
                for (int k = 7; k >= 0; k--) {
                    int n = (addr >> (k * 4)) & 0xF;
                    hx[7-k] = n < 10 ? '0' + n : 'A' + n - 10;
                }
                hx[8] = '\0';
                serial_puts(hx);
            }
            serial_puts(" magic=0x");
            {
                uint32_t val = block->magic;
                char hx[9];
                for (int k = 7; k >= 0; k--) {
                    int n = (val >> (k * 4)) & 0xF;
                    hx[7-k] = n < 10 ? '0' + n : 'A' + n - 10;
                }
                hx[8] = '\0';
                serial_puts(hx);
            }
            serial_puts(" block#");
            {
                char nb[8]; int ni = 0;
                if (count == 0) nb[ni++] = '0';
                else { char t[8]; int ti = 0; int v = count; while(v){t[ti++]='0'+v%10;v/=10;} while(ti)nb[ni++]=t[--ti]; }
                nb[ni] = '\0';
                serial_puts(nb);
            }
            serial_puts("\n");
            return -1;
        }
        block = block->next;
        count++;
        if (count > 100000) {
            serial_puts("[HEAP] CORRUPT: infinite loop\n");
            return -1;
        }
    }
    serial_puts("[HEAP] OK (");
    {
        char nb[8]; int ni = 0;
        if (count == 0) nb[ni++] = '0';
        else { char t[8]; int ti = 0; int v = count; while(v){t[ti++]='0'+v%10;v/=10;} while(ti)nb[ni++]=t[--ti]; }
        nb[ni] = '\0';
        serial_puts(nb);
    }
    serial_puts(" blocks)\n");
    return 0;

print_addr:
    {
        uint32_t addr = (uint32_t)block;
        char hx[9];
        for (int k = 7; k >= 0; k--) {
            int n = (addr >> (k * 4)) & 0xF;
            hx[7-k] = n < 10 ? '0' + n : 'A' + n - 10;
        }
        hx[8] = '\0';
        serial_puts(hx);
    }
    serial_puts("\n");
    return -1;
}
