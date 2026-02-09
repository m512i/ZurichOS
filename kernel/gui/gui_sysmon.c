/* ZurichOS GUI - System Monitor
 * Shows CPU usage, memory stats, and running processes
 */

#include <gui/gui.h>
#include <gui/gui_internal.h>
#include <kernel/smp.h>
#include <kernel/scheduler.h>
#include <kernel/sysinfo.h>
#include <mm/pmm.h>
#include <mm/heap.h>
#include <drivers/framebuffer.h>
#include <string.h>

#define SYSMON_BG       GUI_COLOR_WINDOW_BG
#define SYSMON_LABEL    FB_RGB(150, 150, 150)
#define SYSMON_VALUE    FB_RGB(210, 210, 210)
#define SYSMON_BAR_BG   FB_RGB(35, 35, 35)
#define SYSMON_BAR_CPU  FB_RGB(200, 200, 200)
#define SYSMON_BAR_MEM  FB_RGB(170, 170, 170)
#define SYSMON_BAR_HEAP FB_RGB(140, 140, 140)
#define SYSMON_HEADER   FB_RGB(255, 255, 255)
#define SYSMON_DIVIDER  FB_RGB(45, 45, 45)

static void itoa_simple(uint32_t val, char *buf)
{
    if (val == 0) { buf[0] = '0'; buf[1] = '\0'; return; }
    char tmp[12];
    int i = 0;
    while (val > 0) { tmp[i++] = '0' + (val % 10); val /= 10; }
    for (int j = 0; j < i; j++) buf[j] = tmp[i - 1 - j];
    buf[i] = '\0';
}

static void draw_bar(int x, int y, int w, int h, int pct, uint32_t color)
{
    fb_fill_rect(x, y, w, h, SYSMON_BAR_BG);
    if (pct > 100) pct = 100;
    if (pct > 0) {
        int fill = (w * pct) / 100;
        if (fill < 1) fill = 1;
        fb_fill_rect(x, y, fill, h, color);
    }
    fb_draw_rect(x, y, w, h, SYSMON_DIVIDER);
}

static void sysmon_paint(int win_id, int cx, int cy, int cw, int ch)
{
    (void)win_id; (void)cw; (void)ch;

    int y = cy + 8;
    int lx = cx + 12;
    int val_x = cx + 110;           
    int bar_w = cw - 210;           
    if (bar_w < 40) bar_w = 40;
    int bar_x = val_x;

    
    fb_draw_string(lx, y, "System Monitor", SYSMON_HEADER, SYSMON_BG);
    y += 20;
    fb_draw_hline(cx + 4, y, cw - 8, SYSMON_DIVIDER);
    y += 8;

    fb_draw_string(lx, y, "Hardware", SYSMON_HEADER, SYSMON_BG);
    y += 18;

    {
        const sysinfo_cpu_t *ci = sysinfo_get_cpu();
        fb_draw_string(lx, y, "CPU:", SYSMON_LABEL, SYSMON_BG);
        fb_draw_string(val_x, y, ci->brand, SYSMON_VALUE, SYSMON_BG);
        y += 16;

        fb_draw_string(lx, y, "RAM:", SYSMON_LABEL, SYSMON_BG);
        char rambuf[32];
        itoa_simple(sysinfo_get_ram_mb(), rambuf);
        strcat(rambuf, " MB");
        fb_draw_string(val_x, y, rambuf, SYSMON_VALUE, SYSMON_BG);
        y += 16;

        const sysinfo_gpu_t *gi = sysinfo_get_gpu();
        fb_draw_string(lx, y, "GPU:", SYSMON_LABEL, SYSMON_BG);
        fb_draw_string(val_x, y, gi->device_name, SYSMON_VALUE, SYSMON_BG);
        y += 16;
    }

    y += 6;
    fb_draw_hline(cx + 4, y, cw - 8, SYSMON_DIVIDER);
    y += 8;

    
    fb_draw_string(lx, y, "CPU", SYSMON_HEADER, SYSMON_BG);
    y += 18;

    uint32_t ncpus = smp_get_online_count();
    char numbuf[16];

    for (uint32_t i = 0; i < ncpus && i < 8; i++) {
        per_cpu_t *cpu = smp_get_cpu(i);
        if (!cpu || cpu->state != CPU_STATE_ONLINE) continue;

        int pct = 0;
        if (cpu->total_ticks > 0) {
            uint64_t busy = cpu->total_ticks - cpu->idle_ticks;
            pct = (int)((busy * 100) / cpu->total_ticks);
        }

        char label[16] = "CPU ";
        itoa_simple(i, numbuf);
        strcat(label, numbuf);
        strcat(label, ":");
        fb_draw_string(lx, y, label, SYSMON_LABEL, SYSMON_BG);

        draw_bar(bar_x, y, bar_w, 12, pct, SYSMON_BAR_CPU);

        itoa_simple(pct, numbuf);
        strcat(numbuf, "%");
        fb_draw_string(bar_x + bar_w + 6, y, numbuf, SYSMON_VALUE, SYSMON_BG);
        y += 18;
    }

    y += 6;
    fb_draw_hline(cx + 4, y, cw - 8, SYSMON_DIVIDER);
    y += 8;

    
    fb_draw_string(lx, y, "Memory", SYSMON_HEADER, SYSMON_BG);
    y += 18;

    uint32_t total_mem = pmm_get_total_memory() / 1024; 
    uint32_t used_mem  = pmm_get_used_memory() / 1024;
    (void)pmm_get_free_memory();
    int mem_pct = (total_mem > 0) ? (int)((used_mem * 100) / total_mem) : 0;

    fb_draw_string(lx, y, "Physical:", SYSMON_LABEL, SYSMON_BG);
    draw_bar(bar_x, y, bar_w, 12, mem_pct, SYSMON_BAR_MEM);

    char mem_str[48];
    itoa_simple(used_mem / 1024, mem_str);
    strcat(mem_str, "/");
    itoa_simple(total_mem / 1024, numbuf);
    strcat(mem_str, numbuf);
    strcat(mem_str, " MB");
    fb_draw_string(bar_x + bar_w + 8, y, mem_str, SYSMON_VALUE, SYSMON_BG);
    y += 18;

    
    uint32_t h_allocs, h_frees, h_current, h_bytes, h_peak_a, h_peak_b;
    heap_get_stats(&h_allocs, &h_frees, &h_current, &h_bytes, &h_peak_a, &h_peak_b);

    fb_draw_string(lx, y, "Heap used:", SYSMON_LABEL, SYSMON_BG);
    itoa_simple(h_bytes / 1024, mem_str);
    strcat(mem_str, " KB (");
    itoa_simple(h_current, numbuf);
    strcat(mem_str, numbuf);
    strcat(mem_str, " allocs)");
    fb_draw_string(val_x, y, mem_str, SYSMON_VALUE, SYSMON_BG);
    y += 18;

    fb_draw_string(lx, y, "Heap peak:", SYSMON_LABEL, SYSMON_BG);
    itoa_simple(h_peak_b / 1024, mem_str);
    strcat(mem_str, " KB");
    fb_draw_string(val_x, y, mem_str, SYSMON_VALUE, SYSMON_BG);
    y += 18;

    y += 6;
    fb_draw_hline(cx + 4, y, cw - 8, SYSMON_DIVIDER);
    y += 8;

    
    fb_draw_string(lx, y, "Processes", SYSMON_HEADER, SYSMON_BG);
    y += 18;

    
    fb_draw_string(lx, y, "TID", SYSMON_LABEL, SYSMON_BG);
    fb_draw_string(lx + 40, y, "Name", SYSMON_LABEL, SYSMON_BG);
    fb_draw_string(lx + 180, y, "State", SYSMON_LABEL, SYSMON_BG);
    y += 16;
    fb_draw_hline(cx + 4, y, cw - 8, SYSMON_DIVIDER);
    y += 4;

    
    int max_tasks = 0;
    task_t *all = scheduler_get_tasks(&max_tasks);
    int count = 0;
    for (int i = 0; i < max_tasks && count < 16 && y + 16 < cy + ch; i++) {
        task_t *task = &all[i];
        if (task->state == TASK_STATE_ZOMBIE || task->tid == 0) {
            
            if (task->tid != 0 || task->state == TASK_STATE_ZOMBIE) continue;
        }
        
        if (task->name[0] == '\0') continue;

        itoa_simple(task->tid, numbuf);
        fb_draw_string(lx, y, numbuf, SYSMON_VALUE, SYSMON_BG);

        char name[20];
        strncpy(name, task->name, 19);
        name[19] = '\0';
        fb_draw_string(lx + 40, y, name, SYSMON_VALUE, SYSMON_BG);

        const char *state = "???";
        switch (task->state) {
        case TASK_STATE_RUNNING:  state = "running"; break;
        case TASK_STATE_READY:    state = "ready";   break;
        case TASK_STATE_SLEEPING: state = "sleep";   break;
        case TASK_STATE_BLOCKED:  state = "blocked"; break;
        case TASK_STATE_ZOMBIE:   state = "zombie";  break;
        }
        fb_draw_string(lx + 180, y, state, SYSMON_VALUE, SYSMON_BG);

        y += 16;
        count++;
    }
}

int gui_sysmon_create(void)
{
    int win_id = gui_create_window("System Monitor", 200, 80, 420, 480,
                                    WIN_FLAG_CLOSABLE | WIN_FLAG_RESIZABLE);
    if (win_id < 0) return -1;

    gui_set_paint_callback(win_id, sysmon_paint);
    return win_id;
}
