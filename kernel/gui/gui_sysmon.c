/* ZurichOS GUI - System Monitor
 * Shows CPU usage, memory stats, and running processes
 */

#include <gui/gui.h>
#include <gui/gui_internal.h>
#include <kernel/smp.h>
#include <kernel/scheduler.h>
#include <kernel/process.h>
#include <kernel/sysinfo.h>
#include <mm/pmm.h>
#include <mm/heap.h>
#include <drivers/framebuffer.h>
#include <drivers/pit.h>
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

static int sysmon_win = -1;

void gui_sysmon_tick(void)
{
    if (sysmon_win < 0) return;
    gui_window_t *w = gui_get_window(sysmon_win);
    if (!w) { sysmon_win = -1; return; }
    if (!(w->flags & WIN_FLAG_VISIBLE) || (w->flags & WIN_FLAG_MINIMIZED))
        return;

    for (int i = gui_window_count - 1; i >= 0; i--) {
        int wid = gui_window_order[i];
        gui_window_t *ww = &gui_windows[wid];
        if (ww->id != -1 && (ww->flags & WIN_FLAG_VISIBLE) &&
            !(ww->flags & WIN_FLAG_MINIMIZED)) {
            if (wid == sysmon_win)
                gui_user_dirty_win = sysmon_win;
            return;
        }
    }
}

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

    static uint64_t last_total[MAX_CPUS];
    static uint64_t last_idle[MAX_CPUS];
    static int last_pct[MAX_CPUS];
    static uint64_t last_sample_ms = 0;
    static int primed = 0;

    uint64_t now_ms = pit_get_uptime_ms();
    int resample = (!primed || now_ms - last_sample_ms >= 500);

    for (uint32_t i = 0; i < ncpus && i < MAX_CPUS; i++) {
        per_cpu_t *cpu = smp_get_cpu(i);
        if (!cpu || cpu->state != CPU_STATE_ONLINE) continue;

        int pct = last_pct[i];
        if (resample) {
            uint64_t dt = cpu->total_ticks - last_total[i];
            uint64_t di = cpu->idle_ticks - last_idle[i];
            if (dt > 0) {
                pct = (di >= dt) ? 0 : (int)(((dt - di) * 100) / dt);
                if (pct > 100) pct = 100;
            } else {
                pct = 0;
            }
            last_total[i] = cpu->total_ticks;
            last_idle[i] = cpu->idle_ticks;
            last_pct[i] = pct;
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

    if (resample) {
        last_sample_ms = now_ms;
        primed = 1;
    }

    fb_draw_string(lx, y, "Scheduler: BSP tasks, APs idle",
                   GUI_TEXT_FAINT, SYSMON_BG);
    y += 16;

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

    fb_draw_string(lx, y, "PID", SYSMON_LABEL, SYSMON_BG);
    fb_draw_string(lx + 42, y, "TID", SYSMON_LABEL, SYSMON_BG);
    fb_draw_string(lx + 82, y, "Name", SYSMON_LABEL, SYSMON_BG);
    fb_draw_string(lx + 220, y, "State", SYSMON_LABEL, SYSMON_BG);
    fb_draw_string(lx + 312, y, "Ticks", SYSMON_LABEL, SYSMON_BG);
    y += 16;
    fb_draw_hline(cx + 4, y, cw - 8, SYSMON_DIVIDER);
    y += 4;

    int count = 0;
    uint32_t pindex = 0;
    process_t *proc;
    while ((proc = process_iterate(&pindex)) != NULL &&
           count < 16 && y + 16 < cy + ch) {
        if (proc->state == PROC_STATE_UNUSED) continue;

        uint32_t tid = proc->pid;
        if (proc->ktask) tid = proc->ktask->tid;

        itoa_simple(proc->pid, numbuf);
        fb_draw_string(lx, y, numbuf, SYSMON_VALUE, SYSMON_BG);

        itoa_simple(tid, numbuf);
        fb_draw_string(lx + 42, y, numbuf, SYSMON_VALUE, SYSMON_BG);

        char name[20];
        strncpy(name, proc->name[0] ? proc->name : "?", 19);
        name[19] = '\0';
        fb_draw_string(lx + 82, y, name, SYSMON_VALUE, SYSMON_BG);

        const char *state = process_state_name(proc->state);
        if (!state) state = "unknown";
        fb_draw_string(lx + 220, y, state, SYSMON_VALUE, SYSMON_BG);

        itoa_simple(proc->cpu_time, numbuf);
        fb_draw_string(lx + 312, y, numbuf, SYSMON_VALUE, SYSMON_BG);

        y += 16;
        count++;
    }

    if (count == 0) {
        fb_draw_string(lx, y, "(no processes)", SYSMON_LABEL, SYSMON_BG);
    }
}

int gui_sysmon_create(void)
{
    int win_id = gui_create_window("System Monitor", 200, 80, 440, 600,
                                    WIN_FLAG_CLOSABLE | WIN_FLAG_RESIZABLE);
    if (win_id < 0) return -1;

    sysmon_win = win_id;
    gui_set_paint_callback(win_id, sysmon_paint);
    return win_id;
}
