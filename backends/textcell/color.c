/* SPDX-License-Identifier: LGPL-2.1-or-later */
#include "tcell.h"

/* r,g,b -> nearest of the 16 real, standard CGA/EGA/VGA text-mode
   colors (squared RGB distance) -- unlike the monochrome ST/Mac
   backends' own luminance-threshold approximations, a text screen
   genuinely has this many real colors available, so a real nearest-
   match is both possible and worthwhile here. Moved from draw_dos.c. */
static const u8 pc_palette[16][3] = {
    {0x00, 0x00, 0x00}, {0x00, 0x00, 0xAA}, {0x00, 0xAA, 0x00}, {0x00, 0xAA, 0xAA},
    {0xAA, 0x00, 0x00}, {0xAA, 0x00, 0xAA}, {0xAA, 0x55, 0x00}, {0xAA, 0xAA, 0xAA},
    {0x55, 0x55, 0x55}, {0x55, 0x55, 0xFF}, {0x55, 0xFF, 0x55}, {0x55, 0xFF, 0xFF},
    {0xFF, 0x55, 0x55}, {0xFF, 0x55, 0xFF}, {0xFF, 0xFF, 0x55}, {0xFF, 0xFF, 0xFF}
};

/* `count` is 16 for a foreground, 8 for a background: with the
   adapter's blink attribute on, as the BIOS leaves it, bit 7 of a cell's
   attribute is BLINK, not a bright background -- so a fill nearest
   white (15) made attribute 0xF0, grey with its text blinking. RetroWP's
   Help is filled white, and its page blinked on every machine; a
   screenshot in the off phase looked like a page with nothing on it but
   its selected link (whose own fill is grey, 7). Turning blink off
   (INT 10h AX=1003h) is EGA/VGA only, so the background stays in the
   eight every adapter shows. */
u8 tcell_color(u8 r, u8 g, u8 b, u8 count)
{
    u32 best_dist = 0xFFFFFFFFul;
    u8 best = 0;
    u8 i;

    for (i = 0; i < count; i++) {
        i32 dr = (i32)r - (i32)pc_palette[i][0];
        i32 dg = (i32)g - (i32)pc_palette[i][1];
        i32 db = (i32)b - (i32)pc_palette[i][2];
        u32 dist = (u32)(dr * dr + dg * dg + db * db);

        if (dist < best_dist) {
            best_dist = dist;
            best = i;
        }
    }
    return best;
}
