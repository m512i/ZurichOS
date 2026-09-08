/* Time Syscalls
 * Ring 3 access to the PIT clock and sleep
 */

#include <syscall/syscall_internal.h>
#include <drivers/pit.h>


int32_t sys_get_ticks(uint32_t arg0, uint32_t arg1, uint32_t arg2, uint32_t arg3, uint32_t arg4)
{
    (void)arg0; (void)arg1; (void)arg2; (void)arg3; (void)arg4;
    return (int32_t)pit_get_uptime_ms();
}


int32_t sys_sleep(uint32_t ms, uint32_t arg1, uint32_t arg2, uint32_t arg3, uint32_t arg4)
{
    (void)arg1; (void)arg2; (void)arg3; (void)arg4;
    pit_sleep_ms(ms);
    return 0;
}