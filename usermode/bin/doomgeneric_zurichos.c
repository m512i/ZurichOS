/*
 * doomgeneric backend for ZurichOS.
 *
 * Turns the 640x400 uint32 RGBA software framebuffer produced by Doom
 * into what the ZurichOS GUI performs natively (a 32bpp back buffer),
 * drains input via the app-window event queue, and drives timing from
 * the PIT.
 *
 * Windowed mode (desktop): the kernel creates a real desktop window
 * sized exactly for the 640x400 game, captures key/mouse events into a
 * kernel queue while the window has focus, and paints each frame from a
 * kernel copy of the game buffer. The kernel compositor (timer/scheduler
 * driven) redraws and flips the whole desktop, so the taskbar and other
 * windows stay alive underneath the game; Doom only renders frames and
 * consumes its own input queue.
 *
 * Fullscreen fallback: if no window manager is running the program keeps
 * the old SYS_GUI_SETMODE(1) behavior, identical to the terminal run.
 */

#include <syscall.h>
#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>
#include <string.h>

#include "doomgeneric.h"
#include "doomkeys.h"
#include "i_system.h"

#define SYS_GUI_WIN_CREATE 128
#define SYS_GUI_WIN_BLIT   129
#define SYS_GUI_WIN_EVENT  130
#define SYS_GUI_WIN_CLOSE  131

/*
 * Set-1 scancode -> Doom key. Mirrors the at_to_doom table in i_input.c
 * for non-extended codes (letters/numbers are lowercase ASCII).
 */
static const unsigned char zos_to_doom[128] = {
    0x00,
    KEY_ESCAPE,
    '1', '2', '3', '4', '5', '6', '7', '8', '9', '0',
    '-', '=',
    KEY_BACKSPACE,
    KEY_TAB,
    'q', 'w', 'e', 'r', 't', 'y', 'u', 'i', 'o', 'p',
    '[', ']',
    KEY_ENTER,
    KEY_FIRE,
    'a', 's', 'd', 'f', 'g', 'h', 'j', 'k', 'l',
    ';', '\'', '`',
    KEY_RSHIFT,
    '\\',
    'z', 'x', 'c', 'v', 'b', 'n', 'm',
    ',', '.', '/',
    KEY_RSHIFT,
    KEYP_MULTIPLY,
    KEY_LALT,
    KEY_USE,
    KEY_CAPSLOCK,
    KEY_F1, KEY_F2, KEY_F3, KEY_F4, KEY_F5,
    KEY_F6, KEY_F7, KEY_F8, KEY_F9, KEY_F10,
    KEY_NUMLOCK,
    0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
};

static unsigned char zos_ext_to_doom(unsigned char sc)
{
    switch (sc) {
        case 0x1c: return KEY_ENTER;
        case 0x1d: return KEY_RCTRL;
        case 0x38: return KEY_RALT;
        case 0x35: return KEYP_DIVIDE;
        case 0x47: return KEY_HOME;
        case 0x48: return KEY_UPARROW;
        case 0x49: return KEY_PGUP;
        case 0x4b: return KEY_LEFTARROW;
        case 0x4d: return KEY_RIGHTARROW;
        case 0x4f: return KEY_END;
        case 0x50: return KEY_DOWNARROW;
        case 0x51: return KEY_PGDN;
        case 0x52: return KEY_INS;
        case 0x53: return KEY_DEL;
        default:   return 0x00;
    }
}

#define GUI_EVENT_BUF_SIZE 64

typedef struct {
    int pressed;
    unsigned char key;
} zos_key_t;

static zos_key_t zos_key_queue[GUI_EVENT_BUF_SIZE];
static int zos_key_head = 0;
static int zos_key_tail = 0;

static int zos_win = -1;

static int zos_key_push(int pressed, unsigned char key)
{
    if (((zos_key_tail + 1) % GUI_EVENT_BUF_SIZE) == zos_key_head)
        return 0;
    zos_key_queue[zos_key_tail].pressed = pressed;
    zos_key_queue[zos_key_tail].key = key;
    zos_key_tail = (zos_key_tail + 1) % GUI_EVENT_BUF_SIZE;
    return 1;
}

static void zos_drain_fullscreen_keys(void)
{
    uint32_t ev[5];
    for (;;) {
        if (_syscall1(SYS_GUI_KEY_EVT, (int)&ev[0]) != 1)
            return;

        unsigned char sc = (unsigned char)ev[1];
        int pressed = (int)ev[2];
        int extended = (int)ev[4];
        unsigned char key = 0;

        if (extended)
            key = zos_ext_to_doom(sc);
        else if (sc < 128)
            key = zos_to_doom[sc];

        if (key != 0x00)
            zos_key_push(pressed, key);
    }
}

static void zos_drain_windowed_keys(void)
{
    int ev[5];
    for (;;) {
        int r = _syscall2(SYS_GUI_WIN_EVENT, zos_win, (int)&ev[0]);
        if (r == 0)
            return;
        if (r == 2)
            continue;
        if (r < 0) {
            _syscall1(SYS_EXIT, 0);
        }

        unsigned char sc = (unsigned char)ev[2];
        int pressed = (int)ev[1];
        int extended = (int)ev[4];
        unsigned char key = 0;

        if (extended)
            key = zos_ext_to_doom(sc);
        else if (sc < 128)
            key = zos_to_doom[sc];

        if (key != 0x00)
            zos_key_push(pressed, key);
    }
}

static void zos_drain_keys(void)
{
    if (zos_win >= 0) {
        zos_drain_windowed_keys();
        return;
    }
    zos_drain_fullscreen_keys();
}

static void dg_shutdown(void);

void DG_Init(void)
{
    puts("[DZG:z3]");

    I_AtExit(dg_shutdown, true);

    /* Try windowed mode first: the kernel will refuse unless the desktop
     * is actually running, in which case we fall back to fullscreen. */
    int fbinfo[4] = { 1024, 768, 0, 0 };
    if (_syscall1(SYS_GUI_GETINFO, (int)&fbinfo[0]) != 0) {
        fbinfo[0] = 1024;
        fbinfo[1] = 768;
    }

    int w = 640 + 2, h = 400 + 34 + 1;
    int x = (fbinfo[0] - w) / 2;
    if (x < 0) x = 0;
    int y = (fbinfo[1] - h) / 2;
    if (y < 36) y = 36;

    zos_win = _syscall5(SYS_GUI_WIN_CREATE, (int)"DOOM", x, y, 640, 400);
    if (zos_win < 0) {
        zos_win = -1;
        _syscall1(SYS_GUI_SETMODE, 1);
    }
}

static void dg_shutdown(void)
{
    if (zos_win >= 0) {
        _syscall1(SYS_GUI_WIN_CLOSE, zos_win);
        zos_win = -2;
    } else {
        _syscall1(SYS_GUI_SETMODE, 0);
        _syscall0(SYS_GUI_FLIP);
    }
}

void DG_DrawFrame(void)
{
    if (zos_win >= 0) {
        _syscall5(SYS_GUI_WIN_BLIT, zos_win, (int)DG_ScreenBuffer, 640, 400, 0);
    } else if (zos_win == -1) {
        _syscall5(SYS_GUI_BLIT, (int)DG_ScreenBuffer, 640, 400, 0, 0);
        _syscall0(SYS_GUI_FLIP);
    }
}

uint32_t DG_GetTicksMs(void)
{
    return (uint32_t)_syscall0(SYS_GET_TICKS);
}

void DG_SleepMs(uint32_t ms)
{
    _syscall1(SYS_SLEEP, (int)ms);
}

int DG_GetKey(int *pressed, unsigned char *key)
{
    if (zos_key_tail == zos_key_head) {
        zos_drain_keys();
        if (zos_key_tail == zos_key_head)
            return 0;
    }

    *pressed = zos_key_queue[zos_key_head].pressed;
    *key = zos_key_queue[zos_key_head].key;
    zos_key_head = (zos_key_head + 1) % GUI_EVENT_BUF_SIZE;
    return 1;
}

void DG_SetWindowTitle(const char *title)
{
    (void)title;
}

extern void doomgeneric_Create(int argc, char **argv);

int main(void)
{
    static char arg0[] = "doom";
    static char arg1[] = "-iwad";
    static char arg2[] = "/disks/hda/games/doom1.wad";
    static char *argv[4];
    argv[0] = arg0;
    argv[1] = arg1;
    argv[2] = arg2;
    argv[3] = NULL;

    {
        const char *home = getenv("HOME");
        if (!home || home[0] == '\0')
            home = "/root";
        if (chdir(home) != 0)
            puts("DZG: warning: chdir to HOME failed");
    }

    doomgeneric_Create(3, argv);

    for (;;)
    {
        /* The kernel drives the desktop: the scheduler slice runs the
         * compositor tick between this process's time slices, so windows,
         * taskbar and clock stay alive no matter what we do here. We just
         * render frames and pull input like any window app. */
        doomgeneric_Tick();
    }
}
