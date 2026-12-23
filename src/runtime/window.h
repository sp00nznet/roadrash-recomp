/* The player's window (window.c), and what it needs of the host (host.c). */
#pragma once
#include <windows.h>
#include "softdd_int.h"

void window_settings(int classic);      /* the ini; before the command line */
void window_open(void);
void window_frame(const Surf* s, const PALETTEENTRY* e);   /* softdd: the screen as presented */

enum { HOST_KEY, HOST_MOUSE };
/* HOST_KEY: a virtual key, down. HOST_MOUSE: x, y of the game's 640x480, buttons
 * 1 left, 2 right, 4 middle. From any thread. */
void host_input(int kind, int a, int b, int c);
void* host_cursor(void);                /* the pointer the game shows now, or NULL */
void host_quit(void);
