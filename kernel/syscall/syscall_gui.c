/* GUI Syscalls
 * Provides Ring 3 access to framebuffer, mouse, keyboard, RTC, wallpaper
 * These syscalls allow the desktop environment to run in usermode.
 */

#include <syscall/syscall_internal.h>
#include <drivers/framebuffer.h>
#include <drivers/mouse.h>
#include <drivers/keyboard.h>
#include <drivers/rtc.h>
#include <drivers/serial.h>
#include <drivers/wav.h>
#include <gui/gui.h>
#include <gui/gui_internal.h>
#include <gui/gui_cursor.h>
#include <gui/gui_settings.h>
#include <mm/heap.h>
#include <string.h>

static int gui_console_active = 0;

static void gui_restore_console_mode(void)
{
    extern void shell_input(char c);
    extern void shell_mouse_handler(mouse_event_t *event);
    extern void shell_reset_cwd(void);
    shell_reset_cwd();
    keyboard_set_callback(shell_input);
    mouse_set_event_callback(shell_mouse_handler);
    mouse_restore_vram_hooks();
    mouse_show_cursor();
    fb_console_clear();
    fb_swap_buffers();
    gui_console_active = 0;
}

void syscall_gui_reset_console(void)
{
    if (!gui_console_active) return;
    gui_restore_console_mode();
    serial_puts("[GUI-SYSCALL] Console restored on process exit\n");
}


int32_t sys_gui_getinfo(uint32_t buf, uint32_t arg1, uint32_t arg2, uint32_t arg3, uint32_t arg4)
{
    (void)arg1; (void)arg2; (void)arg3; (void)arg4;
    if (!validate_user_ptr(buf, 16)) return -14;

    framebuffer_t *fb = fb_get_info();
    if (!fb) return -1;

    uint32_t *out = (uint32_t *)buf;
    out[0] = fb->width;
    out[1] = fb->height;
    out[2] = fb->pitch;
    out[3] = fb->bpp;
    return 0;
}


int32_t sys_gui_blit_wallpaper(uint32_t arg0, uint32_t arg1, uint32_t arg2, uint32_t arg3, uint32_t arg4)
{
    (void)arg0; (void)arg1; (void)arg2; (void)arg3; (void)arg4;

    extern uint32_t *gui_wallpaper_get_pixels(void);
    extern int gui_wallpaper_get_width(void);
    extern int gui_wallpaper_get_height(void);

    uint32_t *wp = gui_wallpaper_get_pixels();
    if (!wp) return -1;

    int wp_w = gui_wallpaper_get_width();
    int wp_h = gui_wallpaper_get_height();

    framebuffer_t *fb = fb_get_info();
    if (!fb || !fb->back_buffer) return -1;

    uint32_t ppx = fb->pitch >> 2;
    int copy_w = wp_w;
    if (copy_w > (int)fb->width) copy_w = (int)fb->width;
    int max_h = wp_h;
    if (max_h > (int)fb->height) max_h = (int)fb->height;

    for (int y = 0; y < max_h; y++) {
        memcpy(&fb->back_buffer[y * ppx], &wp[y * wp_w], copy_w * 4);
    }
    return 0;
}


int32_t sys_gui_flip(uint32_t arg0, uint32_t arg1, uint32_t arg2, uint32_t arg3, uint32_t arg4)
{
    (void)arg0; (void)arg1; (void)arg2; (void)arg3; (void)arg4;
    fb_swap_buffers();
    return 0;
}


int32_t sys_gui_blit(uint32_t src, uint32_t sw, uint32_t sh, uint32_t arg3, uint32_t arg4)
{
    (void)arg3; (void)arg4;

    if (sw == 0 || sh == 0) return -22;
    if (sw > 4096 || sh > 4096) return -22;
    if (!validate_user_ptr(src, sw * sh * 4)) return -14;

    framebuffer_t *fb = fb_get_info();
    if (!fb || !fb->back_buffer) return -1;

    uint32_t ppx = fb->pitch >> 2;
    uint32_t *dst = fb->back_buffer;

    if ((int)sw == (int)fb->width && (int)sh == (int)fb->height) {
        for (uint32_t y = 0; y < sh; y++) {
            memcpy(&dst[y * ppx], (const void *)(src + y * sw * 4), sw * 4);
        }
        return 0;
    }

    for (uint32_t y = 0; y < fb->height; y++) {
        uint32_t sy = (y * sh) / fb->height;
        const uint32_t *srow = (const uint32_t *)((const uint8_t *)src + sy * sw * 4);
        for (uint32_t x = 0; x < fb->width; x++) {
            uint32_t sx = (x * sw) / fb->width;
            dst[y * ppx + x] = srow[sx];
        }
    }
    return 0;
}


int32_t sys_gui_mouse(uint32_t buf, uint32_t arg1, uint32_t arg2, uint32_t arg3, uint32_t arg4)
{
    (void)arg1; (void)arg2; (void)arg3; (void)arg4;
    if (!validate_user_ptr(buf, 20)) return -14;

    mouse_state_t *ms = mouse_get_state();
    uint32_t *out = (uint32_t *)buf;
    out[0] = (uint32_t)ms->x;
    out[1] = (uint32_t)ms->y;
    out[2] = ms->buttons;
    out[3] = 0;
    out[4] = 0;
    return 0;
}


int32_t sys_gui_mouse_event(uint32_t buf, uint32_t arg1, uint32_t arg2, uint32_t arg3, uint32_t arg4)
{
    (void)arg1; (void)arg2; (void)arg3; (void)arg4;
    if (!validate_user_ptr(buf, 24)) return -14;

    mouse_event_t ev;
    if (!mouse_get_event(&ev)) return 0;

    int32_t *out = (int32_t *)buf;
    out[0] = ev.type;
    out[1] = ev.x;
    out[2] = ev.y;
    out[3] = ev.button;
    out[4] = ev.buttons;
    out[5] = ev.dy;
    return 1;
}


int32_t sys_gui_key_event(uint32_t buf, uint32_t arg1, uint32_t arg2, uint32_t arg3, uint32_t arg4)
{
    (void)arg1; (void)arg2; (void)arg3; (void)arg4;
    if (!validate_user_ptr(buf, 20)) return -14;

    key_event_t ev;
    if (!keyboard_get_event(&ev)) return 0;

    uint32_t *out = (uint32_t *)buf;
    out[0] = (uint32_t)ev.ascii;
    out[1] = (uint32_t)ev.scancode;
    out[2] = (uint32_t)ev.pressed;
    out[3] = (uint32_t)ev.modifiers;
    out[4] = (uint32_t)ev.extended;
    return 1;
}


int32_t sys_gui_rtc(uint32_t buf, uint32_t arg1, uint32_t arg2, uint32_t arg3, uint32_t arg4)
{
    (void)arg1; (void)arg2; (void)arg3; (void)arg4;
    if (!validate_user_ptr(buf, 12)) return -14;

    rtc_time_t now;
    rtc_get_time(&now);

    uint32_t *out = (uint32_t *)buf;
    out[0] = now.hour;
    out[1] = now.minute;
    out[2] = now.second;
    return 0;
}


int32_t sys_gui_wallpaper(uint32_t path, uint32_t arg1, uint32_t arg2, uint32_t arg3, uint32_t arg4)
{
    (void)arg1; (void)arg2; (void)arg3; (void)arg4;

    if (path != 0) {
        if (!validate_user_string(path, 256)) return -14;
        if (gui_wallpaper_load((const char *)path) != 0)
            gui_wallpaper_generate();
    } else {
        gui_wallpaper_generate();
    }

    extern uint32_t *gui_wallpaper_get_pixels(void);
    return (gui_wallpaper_get_pixels() != 0) ? 0 : -1;
}


int32_t sys_gui_yield(uint32_t arg0, uint32_t arg1, uint32_t arg2, uint32_t arg3, uint32_t arg4)
{
    (void)arg0; (void)arg1; (void)arg2; (void)arg3; (void)arg4;

    extern volatile int cpu_in_idle;

    for (volatile int i = 0; i < 8000; i++) {
        if (keyboard_has_event() || mouse_has_event())
            return 0;
    }
    cpu_in_idle = 1;
    __asm__ volatile("sti; hlt");
    cpu_in_idle = 0;
    return 0;
}


int32_t sys_gui_setmode(uint32_t mode, uint32_t arg1, uint32_t arg2, uint32_t arg3, uint32_t arg4)
{
    (void)arg1; (void)arg2; (void)arg3; (void)arg4;

    if (mode) {

        keyboard_set_callback(NULL);
        mouse_set_event_callback(NULL);
        mouse_hide_cursor();
        fb_set_vram_hooks(NULL, NULL);
        fb_console_clear();
        gui_console_active = 1;
        serial_puts("[GUI-SYSCALL] Entered GUI mode\n");
    } else {

        gui_restore_console_mode();
        serial_puts("[GUI-SYSCALL] Exited GUI mode\n");
    }
    return 0;
}


int32_t sys_gui_draw_char(uint32_t x, uint32_t y, uint32_t ch, uint32_t fg, uint32_t bg)
{
    fb_draw_char((int)x, (int)y, (char)ch, fg, bg);
    return 0;
}


int32_t sys_gui_draw_rect(uint32_t xy, uint32_t wh, uint32_t color, uint32_t mode, uint32_t arg4)
{
    (void)arg4;
    int x = (int)(xy & 0xFFFF);
    int y = (int)(xy >> 16);
    int w = (int)(wh & 0xFFFF);
    int h = (int)(wh >> 16);

    if (mode == 1)
        fb_draw_rect(x, y, w, h, color);
    else
        fb_fill_rect(x, y, w, h, color);
    return 0;
}


int32_t sys_gui_draw_string(uint32_t x, uint32_t y, uint32_t str, uint32_t fg, uint32_t bg)
{
    if (!validate_user_string(str, 512)) return -14;
    fb_draw_string((int)x, (int)y, (const char *)str, fg, bg);
    return 0;
}


int32_t sys_gui_draw_line(uint32_t x, uint32_t y, uint32_t len, uint32_t color, uint32_t dir)
{
    if (dir == 0)
        fb_draw_hline((int)x, (int)y, (int)len, color);
    else
        fb_draw_vline((int)x, (int)y, (int)len, color);
    return 0;
}


int32_t sys_gui_draw_pixel(uint32_t x, uint32_t y, uint32_t color, uint32_t arg3, uint32_t arg4)
{
    (void)arg3; (void)arg4;
    framebuffer_t *fb = fb_get_info();
    if (!fb || !fb->back_buffer) return -1;
    if (x < fb->width && y < fb->height)
        fb->back_buffer[y * (fb->pitch >> 2) + x] = color;
    return 0;
}



static void gui_um_pump(void) {  }


int32_t sys_gui_wm_init(uint32_t arg0, uint32_t arg1, uint32_t arg2, uint32_t arg3, uint32_t arg4)
{
    (void)arg0; (void)arg1; (void)arg2; (void)arg3; (void)arg4;

    keyboard_set_callback(NULL);
    mouse_set_event_callback(NULL);
    mouse_hide_cursor();
    fb_set_vram_hooks(NULL, NULL);
    fb_console_clear();

    wav_set_gui_pump(gui_um_pump);

    gui_init();
    gui_icons_init();
    gui_settings_apply();

    gui_running = 1;
    gui_console_active = 1;
    gui_terminal_create(80, 40, 0, 0);

    gui_notify("Welcome", "ZurichDE is ready (Ring 3)");

    serial_puts("[GUI-SYSCALL] WM initialized\n");
    return 0;
}


int32_t sys_gui_wm_redraw(uint32_t arg0, uint32_t arg1, uint32_t arg2, uint32_t arg3, uint32_t arg4)
{
    (void)arg0; (void)arg1; (void)arg2; (void)arg3; (void)arg4;
    gui_redraw_all();
    fb_swap_buffers();


    {
        mouse_state_t *ms = mouse_get_state();
        framebuffer_t *fb = fb_get_info();
        if (fb && fb->addr)
            gui_cursor_draw(fb->addr, fb->pitch, ms->x, ms->y,
                            (int)fb->width, (int)fb->height);
    }
    return 0;
}


int32_t sys_gui_wm_redraw_cursor(uint32_t arg0, uint32_t arg1, uint32_t arg2, uint32_t arg3, uint32_t arg4)
{
    (void)arg0; (void)arg1; (void)arg2; (void)arg3; (void)arg4;
    gui_redraw_cursor_only();
    return 0;
}


int32_t sys_gui_wm_event(uint32_t arg0, uint32_t arg1, uint32_t arg2, uint32_t arg3, uint32_t arg4)
{
    (void)arg0; (void)arg1; (void)arg2; (void)arg3; (void)arg4;

    /* The kernel compositor drives input routing, ticks, the clock, and the
     * actual repaint+flip here, so the Ring-3 desktop app stays a passive
     * event consumer and the desktop stays alive even without it pumping. */
    return gui_composer_tick();
}


int32_t sys_gui_wm_fini(uint32_t arg0, uint32_t arg1, uint32_t arg2, uint32_t arg3, uint32_t arg4)
{
    (void)arg0; (void)arg1; (void)arg2; (void)arg3; (void)arg4;

    serial_puts("[GUI-SYSCALL] WM shutting down\n");

    gui_destroy_all_windows();
    wav_set_gui_pump(NULL);

    extern void shell_reset_cwd(void);
    extern void shell_input(char c);
    extern void shell_mouse_handler(mouse_event_t *event);
    shell_reset_cwd();
    keyboard_set_callback(shell_input);
    mouse_set_event_callback(shell_mouse_handler);
    mouse_restore_vram_hooks();
    mouse_show_cursor();
    fb_console_clear();
    fb_swap_buffers();

    gui_console_active = 0;
    gui_running = 0;
    serial_puts("[GUI-SYSCALL] WM finished\n");
    return 0;
}

static uint32_t gui_caller_pid(void)
{
    process_t *proc = process_current();
    return proc ? (uint32_t)proc->pid : 0;
}


/* Single call that both drives the WM (input routing, animations, clock,
 * notifications, redraw + flip) and returns a status bitmask, so a Ring-3
 * program (e.g. Doom) can keep the whole desktop alive from its own loop.
 * Now delegated to the shared kernel compositor. */
int32_t sys_gui_wm_pump(uint32_t arg0, uint32_t arg1, uint32_t arg2, uint32_t arg3, uint32_t arg4)
{
    (void)arg0; (void)arg1; (void)arg2; (void)arg3; (void)arg4;
    return gui_composer_tick();
}

int32_t sys_gui_win_create(uint32_t title, uint32_t x, uint32_t y, uint32_t w, uint32_t h)
{
    if (!validate_user_string(title, 256)) return -14;
    return gui_win_create(gui_caller_pid(), (const char *)title,
                          (int)x, (int)y, (int)w, (int)h);
}

int32_t sys_gui_win_blit(uint32_t win, uint32_t src, uint32_t sw, uint32_t sh, uint32_t arg4)
{
    (void)arg4;
    if (sw > 1024 || sh > 768) return -22;
    if (!validate_user_ptr(src, sw * sh * 4)) return -14;
    return gui_win_blit(gui_caller_pid(), (int)win, (const uint8_t *)src,
                        (int)sw, (int)sh);
}

int32_t sys_gui_win_event(uint32_t win, uint32_t buf, uint32_t arg2, uint32_t arg3, uint32_t arg4)
{
    (void)arg2; (void)arg3; (void)arg4;
    if (!validate_user_ptr(buf, 20)) return -14;

    gui_app_event_t ev;
    int r = gui_win_get_event(gui_caller_pid(), (int)win, &ev);
    if (r <= 0) return r;

    int32_t *out = (int32_t *)buf;
    out[0] = ev.type;
    out[1] = ev.a;
    out[2] = ev.b;
    out[3] = ev.c;
    out[4] = ev.d;
    return r;
}

int32_t sys_gui_win_close(uint32_t win, uint32_t arg1, uint32_t arg2, uint32_t arg3, uint32_t arg4)
{
    (void)arg1; (void)arg2; (void)arg3; (void)arg4;
    gui_win_destroy(gui_caller_pid(), (int)win);
    return 0;
}

int32_t sys_gui_win_set_title(uint32_t win, uint32_t title, uint32_t arg2, uint32_t arg3, uint32_t arg4)
{
    (void)arg2; (void)arg3; (void)arg4;
    if (!validate_user_string(title, 256)) return -14;
    return gui_win_set_title(gui_caller_pid(), (int)win, (const char *)title);
}

int32_t sys_gui_win_focus(uint32_t win, uint32_t arg1, uint32_t arg2, uint32_t arg3, uint32_t arg4)
{
    (void)arg1; (void)arg2; (void)arg3; (void)arg4;
    return gui_win_focus(gui_caller_pid(), (int)win);
}

int32_t sys_gui_win_fill(uint32_t win, uint32_t xy, uint32_t wh, uint32_t color, uint32_t arg4)
{
    (void)arg4;
    int x = (int)(xy & 0xFFFF);
    int y = (int)(xy >> 16);
    int w = (int)(wh & 0xFFFF);
    int h = (int)(wh >> 16);
    return gui_win_fill(gui_caller_pid(), (int)win, x, y, w, h, color);
}

int32_t sys_gui_win_text(uint32_t win, uint32_t xy, uint32_t str, uint32_t fg, uint32_t bg)
{
    if (!validate_user_string(str, 512)) return -14;
    int x = (int)(xy & 0xFFFF);
    int y = (int)(xy >> 16);
    return gui_win_text(gui_caller_pid(), (int)win, x, y, (const char *)str, fg, bg);
}

int32_t sys_gui_win_begin(uint32_t win, uint32_t arg1, uint32_t arg2, uint32_t arg3, uint32_t arg4)
{
    (void)arg1; (void)arg2; (void)arg3; (void)arg4;
    return gui_win_begin(gui_caller_pid(), (int)win);
}

int32_t sys_gui_win_end(uint32_t win, uint32_t arg1, uint32_t arg2, uint32_t arg3, uint32_t arg4)
{
    (void)arg1; (void)arg2; (void)arg3; (void)arg4;
    return gui_win_end(gui_caller_pid(), (int)win);
}


int syscall_gui_is_wm_active(void)
{
    return (gui_running != 0) ? 1 : 0;
}


/* No-return helper: re-enters the (kernel-side) desktop loop, then hands
 * the CPU to the shell once the user logs out. Called from sys_exit when
 * the window manager is running, so quitting a GUI program leaves the
 * desktop up instead of dumping back to the console. */
void gui_resume_shell(void)
{
    extern void shell_run(void);
    gui_run();
    shell_run();
}
