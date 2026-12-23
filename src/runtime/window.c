/*
 * window.c - the player's window: pcrecomp's presenter (runtime/present), on
 * a thread and a desktop of its own.
 *
 * The game keeps its topmost 640x480 popup and the child windows its menus
 * are made of, on the private desktop --headless also uses: there they are
 * always whole, on top and at their own size, so they paint, and nothing of
 * theirs shows. The player sees softdd's screen in the presenter's window,
 * and the keys, the mouse and the pad go back to the game's windows as the
 * messages Windows would have sent (host.c).
 */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "native32.h"
#include "softdd.h"
#include "softdd_int.h"
#include "window.h"
#include "present/present.h"

/* ---- the picture: the game's thread leaves the newest, the window takes it */

typedef struct { uint8_t* px; size_t room; uint32_t pal[256]; int w, h, bpp, pitch; } pic;
static pic g_pic[3];
static int g_back = 0, g_front = 1;
static volatile LONG g_ready = 2;      /* | 4: not taken yet */

void window_frame(const Surf* s, const PALETTEENTRY* e) {
    pic* p = &g_pic[g_back];
    size_t n = (size_t)s->pitch * s->h;
    if (n > p->room) p->px = (uint8_t*)realloc(p->px, p->room = n);
    memcpy(p->px, s->bits, n);
    p->w = s->w, p->h = s->h, p->bpp = s->bpp, p->pitch = s->pitch;
    for (int i = 0; i < 256; i++)
        p->pal[i] = e ? (uint32_t)e[i].peRed << 16 | (uint32_t)e[i].peGreen << 8 | e[i].peBlue : (uint32_t)i * 0x010101u;
    g_back = InterlockedExchange(&g_ready, g_back | 4) & 3;
}
static int frame(present_frame* f) {
    if (g_ready & 4) g_front = InterlockedExchange(&g_ready, g_front) & 3;
    const pic* p = &g_pic[g_front];
    if (!p->px) return 0;
    present_frame r = { p->px, p->w, p->h, p->bpp, p->pitch, p->pal, 0, 0 };
    *f = r;
    return 1;
}

/* ---- the player's hands ---------------------------------------------------- */

/* A set-1 code -> the key Windows calls it by. */
static void key(int sc, int down) {
    UINT vk = sc == 0x45 ? VK_PAUSE : sc == 0xE045 ? VK_NUMLOCK : MapVirtualKeyA((UINT)sc, 3 /* MAPVK_VSC_TO_VK_EX */);
    if (vk == VK_LSHIFT || vk == VK_RSHIFT) vk = VK_SHIFT;
    if (vk == VK_LCONTROL || vk == VK_RCONTROL) vk = VK_CONTROL;
    if (vk == VK_LMENU || vk == VK_RMENU) vk = VK_MENU;
    if (vk) host_input(HOST_KEY, (int)vk, down, 0);
}
static void mouse(int x, int y, int buttons) {
    const pic* p = &g_pic[g_front];
    if (p->w && p->w != 640) x = x * 640 / p->w, y = y * 480 / p->h;   /* only the menus have a use for it */
    host_input(HOST_MOUSE, x, y, buttons);
}

/* ---- the settings menu ------------------------------------------------------ */

enum { ID_RES = 1, ID_WIDE = 10 };
static void menu(void* m) {
    static const char* const res[] = { "Race drawn at 640x480", "Race drawn at 1280x960", "Race drawn at 2560x1920" };
    for (int i = 0; i < 3; i++)
        AppendMenuA((HMENU)m, MF_STRING | (raster_k == 1 << i ? MF_CHECKED : 0), ID_RES + i, res[i]);
    AppendMenuA((HMENU)m, MF_STRING | (raster_wide ? MF_CHECKED : 0), ID_WIDE, "Widescreen race (16:9)");
    present_menu_add(m, 0, "(from the next race)");
}
static void command(int id) {
    if (id == ID_WIDE) raster_wide ^= 1;
    else if (id >= ID_RES && id < ID_RES + 3) raster_k = 1 << (id - ID_RES);
    present_ini_set_int("race", "scale", raster_k);
    present_ini_set_int("race", "wide", raster_wide);
}

/* The game's keys by their defaults (0x466618), and its menus by the mouse. */
static const char k_pad_ini[] =
    "; The controller: each input presses a key of the game's (Restroom, Options,\n"
    "; Controls changes those). Keys: a letter, a digit, F1-F12, ENTER, SPACE,\n"
    "; ESCAPE, PAUSE, INS, DEL, HOME, END, PGUP, PGDN, UPARROW..., MOUSE1, NONE.\n"
    "rt = UPARROW\n"             /* accelerate */
    "lt = DOWNARROW\n"           /* brake */
    "stick_left = LEFTARROW\n"
    "stick_right = RIGHTARROW\n"
    "stick_up = UPARROW\n"       /* walking back to the bike, and the menus */
    "stick_down = DOWNARROW\n"
    "dpad_left = LEFTARROW\n"
    "dpad_right = RIGHTARROW\n"
    "dpad_up = UPARROW\n"
    "dpad_down = DOWNARROW\n"
    "lb = HOME\n"                /* lean left */
    "rb = PGUP\n"                /* lean right */
    "x = INS\n"                  /* swing */
    "y = SPACE\n"                /* backhand */
    "a = ENTER\n"                /* kick; in the menus, choose */
    "b = N\n"                    /* nitro */
    "left_stick = D\n"           /* get off the bike */
    "start = PAUSE\n"
    "; the menus' pointer, and its click\n"
    "pointer = right_stick\n"
    "right_stick = MOUSE1\n"
    "back = ESCAPE\n"           /* leave the race; in the menus, the game */;

static int g_classic, g_pad = 1;
static void start(int* w, int* h) {
    if (g_classic) *w = 640, *h = 480;
    if (g_pad) present_pad_keys(k_pad_ini);
}
static void* pointer(void) { return host_cursor(); }

present_hooks present_title = {
    .name = "Road Rash", .shape_w = 16, .shape_h = 9,
    .menu_key = 0x44, .menu_label = "Change the dashboard (the game's F10)",
    .start = start, .frame = frame, .key = key, .mouse = mouse, .menu = menu, .command = command, .cursor = pointer,
};

/* ---- */

void window_settings(int classic) {
    g_classic = classic;
    if (classic) {   /* the game as it was: its own 640x480, whole pixels, no pad of ours; settings apart */
        raster_k = 1, raster_wide = 0, g_pad = 0;
        present_title.section = "classic";
        present_title.scale = PRESENT_INTEGER;
        present_title.menu = NULL;
        present_title.shape_w = 4, present_title.shape_h = 3;
        present_load_settings();
        return;
    }
    present_load_settings();
    int k = present_ini_int("race", "scale", 2);
    raster_k = k >= 4 ? 4 : k >= 2 ? 2 : 1;
    raster_wide = present_ini_int("race", "wide", 1) != 0;
}

static DWORD WINAPI window_thread(LPVOID unused) {
    (void)unused;
    /* the desktop the player's shell is on: this process's own is the private one */
    HDESK d = OpenDesktopA("Default", 0, FALSE, GENERIC_ALL);
    if (!d || !SetThreadDesktop(d)) fprintf(stderr, "[window] no way to the desktop (%lu)\n", GetLastError());
    else present_run();
    printf("[window] closed\n");
    host_quit();
    return 0;
}
void window_open(void) { CloseHandle(CreateThread(NULL, 0, window_thread, NULL, 0, NULL)); }
