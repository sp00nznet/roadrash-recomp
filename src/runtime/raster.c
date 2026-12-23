/*
 * raster.c - the race at more pixels, and wider.
 *
 * The game projects the road, the scenery, the riders and the cars in 16.16
 * coordinates of a view 320 units wide and 240 high, and only then shifts
 * them down to pixels: by 16 for its 320x240 mode, by 15 for 640x480. A
 * smaller shift, a bigger clip rectangle and a bigger surface are therefore
 * the engine's own drawing with more pixels, not a stretched picture. The
 * width of the view is one variable (0x46667C), which its projection centers
 * on and its culling tests against, so a wider one is a wider view.
 *
 * Three lifted functions are wrapped (run_lift.py's HOOKS):
 *   0x40FF40  a batch of polygons to pixels, then drawn: the shift is set here
 *   0x44D300  the draw list: its edge tables hold 480 rows, so a taller
 *             screen is drawn in bands of 480 with the list's rows moved up
 *   0x44C800  the horizon, a bitmap 640 wide: drawn again on each side
 * The dashboard, its meters, the horizon and the text are bitmaps and GDI
 * calls in 640x480: softdd puts them on the bigger surface.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "native32.h"
#include "softdd.h"
#include "softdd_int.h"

void lifted_0040FF40(void);
void lifted_0044C800(void);
void lifted_0044D300(void);

int raster_k = 1;      /* 1, 2 or 4: 640x480, 1280x960, 2560x1920 */
int raster_wide;       /* 16:9 */

int raster_scale(int w, int h, int bpp, int* ox) {
    if (w != 640 || h != 480 || bpp != 8 || !MEM8(0x475380)) return 1;   /* the menus; the game's 320x240 mode */
    *ox = raster_wide ? 106 : 0;                                       /* 852x480 */
    return raster_k;
}

/* The race's back buffer, when it has pixels or width the game knows nothing of. */
static Surf* screen(void) {
    Surf* s = MEM32(0x475410) ? softdd_surf((void*)(uintptr_t)MEM32(0x475410)) : NULL;
    return s;
}

void sub_0040FF40(void) {
    Surf* s = screen();
    int hi = MEM8(0x475380) != 0, k = s ? s->k : 1, ox = s ? s->ox : 0;
    MEM32(0x46667C) = 320 + ox;
    MEM32(0x481FA8) = (hi ? 15 : 16) - (k >> 1);              /* k 1, 2, 4 -> 0, 1, 2 bits more */
    MEM32(0x481FF4) = hi && k == 1 ? 0xFFFFFFFEu : 0xFFFFFFFFu;   /* 640x480 draws on even pixels only */
    MEM32(0x4B7EB8) = ((320 + ox) << hi) * k;
    lifted_0040FF40();
}

void sub_0044D300(void) {
    enum { NODE = 0x40, Y = 0x1C, BAND = 480 };               /* four x,y pairs from +0x18 */
    static uint8_t* save;
    static size_t room;
    Surf* s = screen();
    uint32_t head = MEM32(0x4C5D88), base = 0, n = 0;
    if (!s || (s->k == 1 && !s->ox)) { lifted_0044D300(); return; }
    for (uint32_t p = head; p && s->k > 1; p = MEM32(p), n++) {
        if ((n + 1) * NODE > room) save = (uint8_t*)realloc(save, room = room ? room * 2 : 1 << 16);
        memcpy(save + n * NODE, (void*)(uintptr_t)p, NODE);   /* the walk turns quads round in place */
    }
    MEM32(0x4B7EBC) = BAND - 1;
    softdd_raster = 1;
    for (int band = 0; band < s->k; band++) {
        if (band) {
            uint32_t i = 0;
            for (uint32_t p = head, next; p; p = next, i++) {
                memcpy((void*)(uintptr_t)p, save + i * NODE, NODE);
                next = MEM32(p);
                for (int v = 0; v < 4; v++) MEM32(p + Y + v * 8) -= band * BAND;
            }
            MEM32(0x4C5D88) = head;
            MEM32(0x4B7EC0) = base + band * BAND * s->pitch;
            g_esp -= 4;                                       /* the return address the last one took */
        }
        lifted_0044D300();
        if (!band) base = MEM32(0x4B7EC0);                    /* it locks the surface the first time */
    }
    MEM32(0x4B7EC0) = base;
    softdd_raster = 0;
}

void sub_0044C800(void) {
    uint32_t x = g_ecx, y = g_edx, inset = MEM32(0x475394);
    Surf* s = screen();
    if (s && s->ox)
        for (int side = -640; side <= 640; side += 1280) {
            MEM32(0x475394) = side;
            g_ecx = x - side, g_edx = y;
            g_esp -= 4;
            lifted_0044C800();
        }
    MEM32(0x475394) = inset;
    g_ecx = x, g_edx = y;
    lifted_0044C800();
}
