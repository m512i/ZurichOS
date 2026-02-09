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
#include <mm/heap.h>
#include <string.h>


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
    
    for (volatile int i = 0; i < 8000; i++) {
        
        if (keyboard_has_event() || mouse_has_event())
            return 0;
    }
    __asm__ volatile("sti; hlt");
    return 0;
}


int32_t sys_gui_setmode(uint32_t mode, uint32_t arg1, uint32_t arg2, uint32_t arg3, uint32_t arg4)
{
    (void)arg1; (void)arg2; (void)arg3; (void)arg4;

    if (mode) {
        
        keyboard_set_callback(NULL);
        mouse_set_event_callback(NULL);
        fb_set_vram_hooks(NULL, NULL);
        fb_console_clear();
        serial_puts("[GUI-SYSCALL] Entered GUI mode\n");
    } else {
        
        extern void shell_input(char c);
        extern void shell_mouse_handler(mouse_event_t *event);
        extern void shell_reset_cwd(void);
        shell_reset_cwd();
        keyboard_set_callback(shell_input);
        mouse_set_event_callback(shell_mouse_handler);
        mouse_restore_vram_hooks();
        fb_console_clear();
        fb_swap_buffers();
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
    fb_set_vram_hooks(NULL, NULL);
    fb_console_clear();

    wav_set_gui_pump(gui_um_pump);

    gui_init();
    gui_icons_init();

    if (gui_wallpaper_load("/disks/hda/WALLPPR.BMP") != 0)
        gui_wallpaper_generate();

    gui_running = 1;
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

    int had_events = 0;

    key_event_t kev;
    while (keyboard_get_event(&kev)) {
        gui_handle_key(&kev);
        had_events = 1;
    }

    mouse_event_t mev;
    while (mouse_get_event(&mev)) {
        gui_handle_mouse(&mev);
        had_events = 1;
    }

    wav_tick();
    gui_notify_tick();
    gui_anim_tick();

    static int clock_ctr = 0;
    clock_ctr++;
    if (clock_ctr >= 200) {
        clock_ctr = 0;
        gui_needs_redraw = 1;
    }

    
    int has_anim = 0;
    for (int i = 0; i < GUI_MAX_WINDOWS; i++) {
        if (gui_windows[i].id != -1 && gui_windows[i].anim_type != ANIM_NONE) {
            has_anim = 1;
            break;
        }
    }

    int result = 0;
    if (gui_needs_redraw) result |= 1;
    if (gui_running)      result |= 2;
    if (had_events || has_anim) result |= 4;  
    if (gui_cursor_dirty && !gui_needs_redraw) result |= 8;  
    return result;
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
    fb_console_clear();
    fb_swap_buffers();

    serial_puts("[GUI-SYSCALL] WM finished\n");
    return 0;
}
