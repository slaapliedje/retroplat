/* SPDX-License-Identifier: LGPL-2.1-or-later */
#ifndef RP_X11_INTERNAL_H
#define RP_X11_INTERNAL_H

#include <X11/Xlib.h>
#include "types.h"
#include "platform.h"
#include "papermetrics.h"

/* Private to backends/x11 -- shared between metrics_x11.c (the fonts and
   the twips<->pixel ratio), draw_x11.c (the plat_gc, drawing through
   Xlib) and the application's shell, which owns the display, the window
   and its toolkit (Motif, on the machines RetroWP runs on) and builds an
   x11_gc for whatever it is drawing into, as the Mac, Amiga and Qt
   shells build theirs. Xlib alone, X11R4's: what Atari System V and
   AMIX ship, and what any later server still takes.

   A point is a pixel, as on the Mac and under Qt: twips are 1/20 point,
   so the conversion is an exact /20 and *20, and a 12-point face is
   asked for at 12 pixels. A server's real dots per inch never enter it;
   on a 100-dpi screen the page is smaller than paper, as on a Mac.

   The fonts are the server's core fonts, by XLFD name, in ISO-8859-1
   (the native code page here, as on the Amiga). A family the server has
   only in bitmap sizes is opened at the nearest size it has, and the
   layout measures what is drawn, so the two always agree. Greek,
   Cyrillic and Japanese are drawn from retroplat's own glyphs
   (glyphrun.h), as on the other machines. */

#define X11_TWIPS_PER_POINT 20

i32 x11_twips_to_px(i32 twips);
i32 x11_px_to_twips(i32 px);

/* The display fonts are opened on: the shell's, before any font is. */
void x11_metrics_init(Display *dpy);
Display *x11_metrics_display(void);

typedef struct {
    XFontStruct *fs;        /* NULL: none could be loaded (measures 0) */
    i32 size_px;            /* the size asked for */
    u16 style;              /* PLAT_STYLE_* asked for */
    wp_bool synth_bold;     /* no bold of the family: drawn twice, 1 px apart */
    wp_bool prop;           /* proportional: 'i' and 'm' differ */
    plat_paper_face paper;  /* how it measures with paper metrics on */
} x11_font;

/* plat_gc for this backend. The shell fills it in for what it draws
   into -- a window, or a pixmap it then copies -- with a GC of its own
   that this backend changes freely (foreground, fill style, font, line
   width) and leaves at whatever it last set. depth 1 is a monochrome
   screen (the TT's high resolution under Atari System V): colours are
   black or white and greys are stipples, as on the ST. */
typedef struct {
    Display *dpy;
    Drawable d;
    GC gc;
    Colormap cmap;
    int depth;
} x11_gc;

/* The pixel for r,g,b on gc's screen, allocated once and kept. */
unsigned long x11_pixel(x11_gc *g, u8 r, u8 g_, u8 b);

/* Text with Greek, Cyrillic or Japanese in it (glyphrun.h), in xf: draws
   at x, baseline y, or measures only when gc is NULL; answers the width
   in pixels. */
i32 x11_glyphrun(plat_gc *gc, const x11_font *xf, i32 x, i32 y,
                 const u8 *utf8, u32 len, u8 r, u8 g, u8 b);

/* How far x11_glyphrun's wide characters reach above xf's baseline and
   below it, in pixels (glyphrun.h's rp_glyphrun_wide_extent). */
void x11_wide_extent(const x11_font *xf, i32 *above, i32 *below);

#endif /* RP_X11_INTERNAL_H */
