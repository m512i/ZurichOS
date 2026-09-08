/* ZurichOS GUI - Desktop, Events, Main Loop
 * Start menu, context menu, event dispatch, gui_run
 */

#include <gui/gui_internal.h>
#include <gui/gui_cursor.h>
#include <browser/browser.h>
#include <drivers/wav.h>
#include <drivers/pit.h>
#include <kernel/elf.h>


int gui_menu_active = 0;
int gui_menu_x = 0, gui_menu_y = 0;
int gui_menu_hover = -1;
static int next_term_x = 120, next_term_y = 60;

static menu_item_t start_items[] = {
    {"  Terminal      ", ACT_TERMINAL},
    {"  File Manager  ", ACT_FILEMANAGER},
    {"  Browser       ", ACT_BROWSER},
    {"  Notepad       ", ACT_EDITOR},
    {"  System Monitor", ACT_SYSMON},
    {"  About         ", ACT_ABOUT},
    {"  Log Out       ", ACT_LOGOUT},
};
#define START_ITEM_COUNT 7

static menu_item_t ctx_items[] = {
    {"  New Terminal  ", ACT_TERMINAL},
    {"  File Manager  ", ACT_FILEMANAGER},
    {"  Browser       ", ACT_BROWSER},
    {"  Notepad       ", ACT_EDITOR},
    {"  System Monitor", ACT_SYSMON},
    {"  About ZurichOS", ACT_ABOUT},
};
#define CTX_ITEM_COUNT 6



static int prev_cx = -1, prev_cy = -1;
static int prev_hot_x = 0, prev_hot_y = 0;

void gui_redraw_all(void)
{
    gui_draw_desktop();
    gui_icons_draw();

    for (int i = 0; i < gui_window_count; i++) {
        int wid = gui_window_order[i];
        if (gui_windows[wid].id != -1) {
            gui_draw_window(&gui_windows[wid]);
        }
    }

    gui_draw_taskbar();

    if (gui_menu_active == MENU_START) {
        int sm_h = START_ITEM_COUNT * 28 + 12;
        int my = gui_screen_h - GUI_TASKBAR_HEIGHT - sm_h;

        int sm_start_w = 40, sm_n = 0;
        for (int ii = 0; ii < gui_window_count; ii++)
            if (gui_windows[gui_window_order[ii]].id != -1) sm_n++;
        int sm_cw = sm_start_w + (sm_n > 0 ? 8 + sm_n * 46 : 0);
        int sm_x = (gui_screen_w - sm_cw) / 2;
        gui_draw_menu(start_items, START_ITEM_COUNT, sm_x, my);
    } else if (gui_menu_active == MENU_CONTEXT) {
        gui_draw_menu(ctx_items, CTX_ITEM_COUNT, gui_menu_x, gui_menu_y);
    }


    gui_notify_draw();


    {
        mouse_state_t *ms = mouse_get_state();
        const cursor_def_t *cur = gui_cursor_get_current();
        prev_cx = ms->x;
        prev_cy = ms->y;
        prev_hot_x = cur->hot_x;
        prev_hot_y = cur->hot_y;
    }

    gui_needs_redraw = 0;
    gui_cursor_dirty = 0;
}


void gui_redraw_cursor_only(void)
{
    mouse_state_t *ms = mouse_get_state();
    int nx = ms->x, ny = ms->y;


    {
        const cursor_def_t *cur = gui_cursor_get_current();
        if (nx == prev_cx && ny == prev_cy &&
            cur->hot_x == prev_hot_x && cur->hot_y == prev_hot_y) {
            gui_cursor_dirty = 0;
            return;
        }
    }

    framebuffer_t *fb = fb_get_info();
    if (!fb || !fb->back_buffer || fb->back_buffer == fb->addr) {

        gui_needs_redraw = 1;
        gui_cursor_dirty = 0;
        return;
    }


    if (prev_cx >= 0) {
        int ox = prev_cx - prev_hot_x;
        int oy = prev_cy - prev_hot_y;
        int rw = CURSOR_W, rh = CURSOR_H;
        uint32_t stride = fb->pitch >> 2;
        for (int dy = 0; dy < rh; dy++) {
            int py = oy + dy;
            if (py < 0 || py >= (int)fb->height) continue;
            int sx = ox, cw = rw;
            if (sx < 0) { cw += sx; sx = 0; }
            if (sx + cw > (int)fb->width) cw = (int)fb->width - sx;
            if (cw > 0) memcpy(&fb->addr[py * stride + sx],
                               &fb->back_buffer[py * stride + sx], cw * 4);
        }
    }


    gui_cursor_draw(fb->addr, fb->pitch, nx, ny, (int)fb->width, (int)fb->height);

    {
        const cursor_def_t *cur = gui_cursor_get_current();
        prev_cx = nx;
        prev_cy = ny;
        prev_hot_x = cur->hot_x;
        prev_hot_y = cur->hot_y;
    }
    gui_cursor_dirty = 0;
}



static void do_menu_action(int action)
{
    gui_menu_active = MENU_NONE;
    switch (action) {
    case ACT_TERMINAL:
        gui_terminal_create(next_term_x, next_term_y, 0, 0);
        next_term_x += 30;
        next_term_y += 30;
        if (next_term_x > 400) next_term_x = 80;
        if (next_term_y > 300) next_term_y = 40;
        break;
    case ACT_ABOUT: {
        int w = gui_create_window("About ZurichOS", 300, 200, 300, 180,
                                   WIN_FLAG_CLOSABLE | WIN_FLAG_RESIZABLE);
        if (w >= 0) gui_set_paint_callback(w, gui_about_paint);
        break;
    }
    case ACT_SYSMON:
        gui_sysmon_create();
        break;
    case ACT_FILEMANAGER:
        gui_filemanager_create();
        break;
    case ACT_EDITOR:
        gui_editor_create(NULL);
        break;
    case ACT_BROWSER:
        gui_browser_create();
        break;
    case ACT_DOOM: {
        /* Launch the game the same way the file manager runs an executable:
         * elf_execute() runs it as a preemptable ring-3 task and returns
         * when the process exits; Doom's sys_exit hands the desktop back. */
        user_process_t *proc = elf_load_from_file("/disks/hda/bin/doom");
        if (!proc) {
            gui_notify("Doom", "/disks/hda/bin/doom not found");
            break;
        }
        elf_execute(proc);
        break;
    }
    case ACT_LOGOUT:
        gui_running = 0;
        break;
    }
    gui_needs_redraw = 1;
}

void gui_icon_activate(int action)
{
    do_menu_action(action);
}



static int dragging_win = -1;
static int resizing_win = -1;

static int menu_hit_test(int mx, int my, int item_count)
{
    int item_h = 28;
    int pad = 6;
    int mh = item_count * item_h + pad * 2;
    int mw = 200;
    if (!gui_point_in_rect(mx, my, gui_menu_x, gui_menu_y, mw, mh)) return -1;
    int idx = (my - gui_menu_y - pad) / item_h;
    if (idx < 0 || idx >= item_count) return -1;
    return idx;
}

void gui_handle_mouse(mouse_event_t *ev)
{
    int mx = ev->x, my = ev->y;


    if (ev->type == MOUSE_EVENT_PRESS && ev->button == MOUSE_BUTTON_LEFT) {

        if (gui_notify_click(mx, my)) return;


        if (gui_menu_active == MENU_START) {
            int idx = menu_hit_test(mx, my, START_ITEM_COUNT);
            if (idx >= 0) {
                do_menu_action(start_items[idx].action);
                return;
            }
            gui_menu_active = MENU_NONE;
            gui_needs_redraw = 1;
        } else if (gui_menu_active == MENU_CONTEXT) {
            int idx = menu_hit_test(mx, my, CTX_ITEM_COUNT);
            if (idx >= 0) {
                do_menu_action(ctx_items[idx].action);
                return;
            }
            gui_menu_active = MENU_NONE;
            gui_needs_redraw = 1;
        }


        if (my >= gui_screen_h - GUI_TASKBAR_HEIGHT) {


            int start_w = 40, btn_w = 44, btn_gap = 2;
            int n_btns = 0;
            for (int ii = 0; ii < gui_window_count; ii++)
                if (gui_windows[gui_window_order[ii]].id != -1) n_btns++;
            int center_w = start_w + (n_btns > 0 ? 8 + n_btns * (btn_w + btn_gap) : 0);
            int tb_cx = (gui_screen_w - center_w) / 2;
            int tb_sy = gui_screen_h - GUI_TASKBAR_HEIGHT + 6;
            int tb_sh = GUI_TASKBAR_HEIGHT - 12;


            if (gui_point_in_rect(mx, my, tb_cx, tb_sy, start_w, tb_sh)) {
                gui_menu_active = (gui_menu_active == MENU_START) ? MENU_NONE : MENU_START;
                gui_menu_hover = -1;
                gui_needs_redraw = 1;
                return;
            }

            int abx = tb_cx + start_w + 8;
            for (int i = 0; i < gui_window_count; i++) {
                int wid = gui_window_order[i];
                if (gui_windows[wid].id == -1) continue;
                if (gui_point_in_rect(mx, my, abx, tb_sy, btn_w, tb_sh)) {
                    gui_window_t *tw = &gui_windows[wid];
                    if (tw->anim_type != ANIM_NONE) { abx += btn_w + btn_gap; continue; }
                    if (wid == gui_focused_id && !(tw->flags & WIN_FLAG_MINIMIZED)) {

                        int tbx = abx + btn_w/2, tby = gui_screen_h - GUI_TASKBAR_HEIGHT/2;
                        gui_anim_start(wid, ANIM_MINIMIZE,
                                       tw->x, tw->y, tw->w, tw->h,
                                       tbx - 20, tby - 10, 40, 20);
                    } else {

                        int tbx = abx + btn_w/2, tby = gui_screen_h - GUI_TASKBAR_HEIGHT/2;
                        gui_anim_start(wid, ANIM_RESTORE,
                                       tbx - 20, tby - 10, 40, 20,
                                       tw->x, tw->y, tw->w, tw->h);
                        gui_focus_window(wid);
                    }
                    gui_needs_redraw = 1;
                    return;
                }
                abx += btn_w + btn_gap;
            }
            return;
        }


        int wid = gui_window_at(mx, my);
        if (wid >= 0) {
            gui_focus_window(wid);
            gui_window_t *w = &gui_windows[wid];

            if (gui_in_close_btn(w, mx, my)) {
                gui_destroy_window(wid);
                return;
            }
            if (gui_in_minimize_btn(w, mx, my)) {
                if (w->anim_type == ANIM_NONE) {

                    int tbx = gui_screen_w / 2, tby = gui_screen_h - GUI_TASKBAR_HEIGHT / 2;
                    gui_anim_start(wid, ANIM_MINIMIZE,
                                   w->x, w->y, w->w, w->h,
                                   tbx - 20, tby - 10, 40, 20);
                }
                gui_needs_redraw = 1;
                return;
            }
            if (gui_in_maximize_btn(w, mx, my)) {
                if (w->anim_type != ANIM_NONE) { gui_needs_redraw = 1; return; }
                if (w->flags & WIN_FLAG_MAXIMIZED) {

                    gui_anim_start(wid, ANIM_UNMAXIMIZE,
                                   w->x, w->y, w->w, w->h,
                                   w->saved_x, w->saved_y, w->saved_w, w->saved_h);
                } else {

                    w->saved_x = w->x; w->saved_y = w->y;
                    w->saved_w = w->w; w->saved_h = w->h;
                    gui_anim_start(wid, ANIM_MAXIMIZE,
                                   w->x, w->y, w->w, w->h,
                                   0, 0, gui_screen_w, gui_screen_h - GUI_TASKBAR_HEIGHT);
                }
                gui_needs_redraw = 1;
                return;
            }

            {
                int edge = gui_resize_edge(w, mx, my);
                if (edge != RESIZE_NONE) {
                    w->flags |= WIN_FLAG_RESIZING;
                    w->resize_edge = edge;
                    w->resize_ox = mx;
                    w->resize_oy = my;
                    w->resize_ow = w->w;
                    w->resize_oh = w->h;
                    w->resize_osx = w->x;
                    w->resize_osy = w->y;
                    resizing_win = wid;
                    return;
                }
            }
            if (gui_in_titlebar(w, mx, my)) {
                w->flags |= WIN_FLAG_DRAGGING;
                w->drag_ox = mx - w->x;
                w->drag_oy = my - w->y;
                dragging_win = wid;
                return;
            }
            if (w->on_mouse) {
                int cx = gui_win_content_x(wid);
                int cy = gui_win_content_y(wid);
                w->on_mouse(wid, ev->type, mx - cx, my - cy, ev->button);
            }
        }
    }


    if (ev->type == MOUSE_EVENT_PRESS && ev->button == MOUSE_BUTTON_LEFT) {
        if (gui_icons_mouse(ev->type, mx, my, ev->button)) {
            gui_needs_redraw = 1;
            return;
        }
    }


    if (ev->type == MOUSE_EVENT_DBLCLICK && ev->button == MOUSE_BUTTON_LEFT) {
        if (gui_icons_mouse(ev->type, mx, my, ev->button)) {
            gui_needs_redraw = 1;
            return;
        }
    }


    if (ev->type == MOUSE_EVENT_PRESS && ev->button == MOUSE_BUTTON_RIGHT) {
        if (gui_menu_active) {
            gui_menu_active = MENU_NONE;
        } else if (my < gui_screen_h - GUI_TASKBAR_HEIGHT && gui_window_at(mx, my) < 0) {
            gui_menu_active = MENU_CONTEXT;
            gui_menu_x = mx;
            gui_menu_y = my;
            gui_menu_hover = -1;
        }
        gui_needs_redraw = 1;
    }


    if (ev->type == MOUSE_EVENT_RELEASE && ev->button == MOUSE_BUTTON_LEFT) {

        gui_icons_mouse(ev->type, mx, my, ev->button);

        if (dragging_win >= 0) {
            gui_windows[dragging_win].flags &= ~WIN_FLAG_DRAGGING;
            dragging_win = -1;
            gui_needs_redraw = 1;
        } else if (resizing_win >= 0) {
            gui_window_t *rw = &gui_windows[resizing_win];
            rw->flags &= ~WIN_FLAG_RESIZING;
            if (rw->on_resize)
                rw->on_resize(resizing_win, rw->w, rw->h);
            resizing_win = -1;
            gui_needs_redraw = 1;
        } else if (gui_focused_id >= 0 && gui_windows[gui_focused_id].on_mouse) {
            gui_window_t *w = &gui_windows[gui_focused_id];
            int ccx = gui_win_content_x(gui_focused_id);
            int ccy = gui_win_content_y(gui_focused_id);
            w->on_mouse(gui_focused_id, ev->type, mx - ccx, my - ccy, ev->button);
            gui_needs_redraw = 1;
        }
    }


    if (ev->type == MOUSE_EVENT_SCROLL) {
        if (gui_focused_id >= 0 && gui_windows[gui_focused_id].on_mouse) {
            gui_windows[gui_focused_id].on_mouse(gui_focused_id, ev->type,
                                                   mx, my, ev->dy);
            gui_needs_redraw = 1;
        }
    }


    if (ev->type == MOUSE_EVENT_DRAG || ev->type == MOUSE_EVENT_MOVE) {

        if (!gui_needs_redraw) gui_cursor_dirty = 1;

        if (ev->type == MOUSE_EVENT_DRAG) {
            gui_icons_mouse(ev->type, mx, my, ev->button);
        }

        if (resizing_win >= 0 && (ev->buttons & MOUSE_BUTTON_LEFT)) {
            gui_window_t *w = &gui_windows[resizing_win];
            int dx = mx - w->resize_ox;
            int dy = my - w->resize_oy;
            int nw = w->resize_ow, nh = w->resize_oh;
            int nx = w->resize_osx, ny = w->resize_osy;
            int edge = w->resize_edge;

            if (edge == RESIZE_RIGHT || edge == RESIZE_TOP_RIGHT || edge == RESIZE_BOTTOM_RIGHT)
                nw = w->resize_ow + dx;
            if (edge == RESIZE_BOTTOM || edge == RESIZE_BOTTOM_LEFT || edge == RESIZE_BOTTOM_RIGHT)
                nh = w->resize_oh + dy;
            if (edge == RESIZE_LEFT || edge == RESIZE_TOP_LEFT || edge == RESIZE_BOTTOM_LEFT) {
                nw = w->resize_ow - dx;
                nx = w->resize_osx + dx;
            }
            if (edge == RESIZE_TOP || edge == RESIZE_TOP_LEFT || edge == RESIZE_TOP_RIGHT) {
                nh = w->resize_oh - dy;
                ny = w->resize_osy + dy;
            }


            if (nw < GUI_MIN_WIN_W) { nw = GUI_MIN_WIN_W; if (nx != w->resize_osx) nx = w->resize_osx + w->resize_ow - GUI_MIN_WIN_W; }
            if (nh < GUI_MIN_WIN_H) { nh = GUI_MIN_WIN_H; if (ny != w->resize_osy) ny = w->resize_osy + w->resize_oh - GUI_MIN_WIN_H; }

            w->x = nx; w->y = ny;
            w->w = nw; w->h = nh;
            gui_needs_redraw = 1;
        }

        if (dragging_win >= 0 && (ev->buttons & MOUSE_BUTTON_LEFT)) {
            gui_window_t *w = &gui_windows[dragging_win];
            w->x = mx - w->drag_ox;
            w->y = my - w->drag_oy;
            if (w->x < 0) w->x = 0;
            if (w->y < 0) w->y = 0;
            if (w->x + w->w > gui_screen_w) w->x = gui_screen_w - w->w;
            if (w->y + w->h > gui_screen_h - GUI_TASKBAR_HEIGHT)
                w->y = gui_screen_h - GUI_TASKBAR_HEIGHT - w->h;
            gui_needs_redraw = 1;
        }


        if (ev->type == MOUSE_EVENT_DRAG && dragging_win < 0 && resizing_win < 0) {
            if (gui_focused_id >= 0 && gui_windows[gui_focused_id].on_mouse) {
                gui_window_t *w = &gui_windows[gui_focused_id];
                int ccx = gui_win_content_x(gui_focused_id);
                int ccy = gui_win_content_y(gui_focused_id);
                w->on_mouse(gui_focused_id, ev->type, mx - ccx, my - ccy, ev->button);
            }
        }


        if (gui_menu_active == MENU_START) {
            gui_menu_hover = menu_hit_test(mx, my, START_ITEM_COUNT);
        } else if (gui_menu_active == MENU_CONTEXT) {
            gui_menu_hover = menu_hit_test(mx, my, CTX_ITEM_COUNT);
        }


        int old_hover = gui_hover_close_win;
        gui_hover_close_win = -1;
        for (int i = gui_window_count - 1; i >= 0; i--) {
            int wid = gui_window_order[i];
            gui_window_t *w = &gui_windows[wid];
            if (w->id == -1 || !(w->flags & WIN_FLAG_VISIBLE)) continue;
            if (gui_in_close_btn(w, mx, my)) {
                gui_hover_close_win = wid;
                break;
            }
        }
        if (gui_hover_close_win != old_hover) gui_needs_redraw = 1;


        {
            int new_cursor = CURSOR_ARROW;

            if (dragging_win >= 0) {
                new_cursor = CURSOR_MOVE;
            } else if (resizing_win >= 0) {
                int edge = gui_windows[resizing_win].resize_edge;
                if (edge == RESIZE_LEFT || edge == RESIZE_RIGHT)
                    new_cursor = CURSOR_RESIZE_H;
                else if (edge == RESIZE_TOP || edge == RESIZE_BOTTOM)
                    new_cursor = CURSOR_RESIZE_V;
                else
                    new_cursor = CURSOR_RESIZE_DIAG;
            } else {

                int wid = gui_window_at(mx, my);
                if (wid >= 0) {
                    gui_window_t *w = &gui_windows[wid];
                    int edge = gui_resize_edge(w, mx, my);
                    if (edge != 0 && (w->flags & WIN_FLAG_RESIZABLE) &&
                        !(w->flags & WIN_FLAG_MAXIMIZED)) {
                        if (edge == RESIZE_LEFT || edge == RESIZE_RIGHT)
                            new_cursor = CURSOR_RESIZE_H;
                        else if (edge == RESIZE_TOP || edge == RESIZE_BOTTOM)
                            new_cursor = CURSOR_RESIZE_V;
                        else
                            new_cursor = CURSOR_RESIZE_DIAG;
                    } else if (gui_in_close_btn(w, mx, my) ||
                               gui_in_minimize_btn(w, mx, my) ||
                               gui_in_maximize_btn(w, mx, my)) {
                        new_cursor = CURSOR_HAND;
                    } else if (gui_in_titlebar(w, mx, my)) {
                        new_cursor = CURSOR_ARROW;
                    } else {

                        new_cursor = CURSOR_ARROW;
                    }
                } else if (gui_menu_active != MENU_NONE) {
                    new_cursor = CURSOR_ARROW;
                } else {

                    int ty = gui_screen_h - GUI_TASKBAR_HEIGHT;
                    if (my >= ty) {
                        new_cursor = CURSOR_HAND;
                    } else {
                        new_cursor = CURSOR_ARROW;
                    }
                }
            }

            gui_cursor_set_state(new_cursor);
        }
    }
}


#define SC_TAB  0x0F
#define SC_F4   0x3E

void gui_handle_key(key_event_t *ev)
{
    int nofilter = 0;
    if (gui_focused_id >= 0 &&
        (gui_windows[gui_focused_id].flags & WIN_FLAG_NOFILTER))
        nofilter = 1;

    if (!ev->pressed && !nofilter) return;

    if ((ev->modifiers & KEY_MOD_ALT) && ev->scancode == SC_TAB && !ev->extended && !nofilter) {

        int visible[GUI_MAX_WINDOWS];
        int vcount = 0;
        for (int i = 0; i < gui_window_count; i++) {
            int wid = gui_window_order[i];
            if (gui_windows[wid].id != -1 && !(gui_windows[wid].flags & WIN_FLAG_MINIMIZED))
                visible[vcount++] = wid;
        }
        if (vcount <= 1) return;

        int cur = -1;
        for (int i = 0; i < vcount; i++) {
            if (visible[i] == gui_focused_id) { cur = i; break; }
        }

        int next = (cur + 1) % vcount;
        gui_focus_window(visible[next]);
        gui_needs_redraw = 1;
        return;
    }


    if ((ev->modifiers & KEY_MOD_ALT) && ev->scancode == SC_F4 && !ev->extended) {
        if (gui_focused_id >= 0 && (gui_windows[gui_focused_id].flags & WIN_FLAG_CLOSABLE)) {
            gui_destroy_window(gui_focused_id);
            gui_needs_redraw = 1;
        }
        return;
    }


    if (!ev->ascii && !ev->extended && !nofilter) return;


    if (ev->ascii == 27 && gui_menu_active) {
        gui_menu_active = MENU_NONE;
        gui_needs_redraw = 1;
        return;
    }


    if (gui_focused_id >= 0 && gui_windows[gui_focused_id].on_key) {
        gui_windows[gui_focused_id].on_key(gui_focused_id, ev);
        gui_needs_redraw = 1;
    }
}



static void gui_pump_events(void)
{
    key_event_t kev;
    while (keyboard_get_event(&kev)) {
        gui_handle_key(&kev);
    }

    mouse_event_t mev;
    while (mouse_get_event(&mev)) {
        gui_handle_mouse(&mev);
    }

    if (gui_needs_redraw) {
        gui_redraw_all();
        fb_swap_buffers();
    }
}

int gui_composer_tick(void)
{
    /* Run at most once per PIT tick no matter how many callers (syscalls,
     * kernel loop, scheduler slice). Keeps clock/animation cadence fixed. */
    static uint64_t last_compose_pit = 0;
    static int last_status = 0;
    if (pit_get_ticks() == last_compose_pit) return last_status;
    last_compose_pit = pit_get_ticks();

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

    static int compose_clock = 0;
    compose_clock++;
    if (compose_clock >= 200) {
        compose_clock = 0;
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

    if (gui_needs_redraw) {
        gui_redraw_all();
        fb_swap_buffers();
        mouse_state_t *ms = mouse_get_state();
        framebuffer_t *fb = fb_get_info();
        if (fb && fb->addr)
            gui_cursor_draw(fb->addr, fb->pitch, ms->x, ms->y,
                            (int)fb->width, (int)fb->height);
    } else if (gui_cursor_dirty) {
        gui_redraw_cursor_only();
    }

    last_status = result;
    return result;
}

void gui_run(void)
{
    gui_running = 1;


    keyboard_set_callback(NULL);
    mouse_set_event_callback(NULL);
    fb_set_vram_hooks(NULL, NULL);
    fb_console_clear();


    wav_set_gui_pump(gui_pump_events);

    serial_puts("[GUI] Entering ZurichDE\n");

    gui_icons_init();


    if (gui_wallpaper_load("/disks/hda/WALLPPR.BMP") != 0)
        gui_wallpaper_generate();

    gui_notify("Welcome", "ZurichDE is ready");

    gui_redraw_all();
    fb_swap_buffers();

    {
        framebuffer_t *fb = fb_get_info();
        if (fb && fb->addr) {
            mouse_state_t *ms = mouse_get_state();
            gui_cursor_draw(fb->addr, fb->pitch, ms->x, ms->y,
                            (int)fb->width, (int)fb->height);
        }
    }

    while (gui_running) {
        gui_composer_tick();

        extern volatile int cpu_in_idle;
        cpu_in_idle = 1;
        __asm__ volatile("sti; hlt");
        cpu_in_idle = 0;
    }


    serial_puts("[GUI] Exiting ZurichDE\n");


    gui_destroy_all_windows();


    wav_set_gui_pump(NULL);


    extern void shell_reset_cwd(void);
    shell_reset_cwd();


    extern void shell_input(char c);
    extern void shell_mouse_handler(mouse_event_t *event);
    keyboard_set_callback(shell_input);
    mouse_set_event_callback(shell_mouse_handler);


    mouse_restore_vram_hooks();

    fb_console_clear();
    fb_swap_buffers();
}
