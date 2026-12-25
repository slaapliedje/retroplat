/* SPDX-License-Identifier: LGPL-2.1-or-later */
#ifndef RP_FT_INTERNAL_H
#define RP_FT_INTERNAL_H

#include "types.h"
#include "platform.h"
#include "papermetrics.h"

/* backends/ft: text and drawing into a plain buffer of 32-bit pixels,
   with FreeType for the letters and fontconfig to find the fonts. It
   knows no window system, so it serves any modern toolkit that can show
   a bitmap -- EFL (backends/efl) is the first -- and an off-screen
   render. The application owns the buffer and shows it; it builds an
   ft_gc for it, as the X11, Mac and Qt shells build theirs.

   Letters are Unicode throughout: a character the chosen face lacks
   (Greek, Cyrillic, a Kanji) is taken from whichever installed font has
   it, so retroplat's own glyphs (glyphrun.h) are not needed here.

   Strict C89, like the X11 backend; a 32-bit int is assumed. */

/* A pixel is 0xAARRGGBB in the machine's own order (Evas's, Cairo's and
   Qt's ARGB32), always opaque. Its own type, since u32 is an unsigned
   long: 64 bits on the machines this runs on. stride is in pixels. */
typedef unsigned int ft_pixel;

typedef struct {
    ft_pixel *px;
    i32 w, h, stride;
} ft_gc;

/* How many pixels an inch of the page is: 96 to begin with, the usual
   desktop's, where a pixel is exactly 15 twips. Set it before any font
   is opened; a desktop scaled up by half would pass 144. */
void ft_set_dpi(i32 dpi);
i32 ft_twips_to_px(i32 twips);
/* Rounded up, so that ft_twips_to_px(ft_px_to_twips(n)) is n. */
i32 ft_px_to_twips(i32 px);

/* Swaps black and white under a rectangle: a selection. */
void ft_invert_rect(ft_gc *gc, i32 x, i32 y, i32 w, i32 h);

/* Frees every face and letter kept. The fonts opened must be closed. */
void ft_shutdown(void);

/* ---- Between metrics_ft.c and draw_ft.c ------------------------------- */

struct ft_family;   /* one installed face, open */

typedef struct {
    struct ft_family *fam;  /* NULL: no font at all is installed */
    i32 size;               /* pixels to the em, in 64ths */
    u16 style;              /* PLAT_STYLE_* asked for */
    plat_paper_face paper;
} ft_font;

/* A letter drawn: 8-bit coverage, w x h, `left` right of the pen and
   `top` above the baseline; advance in 64ths of a pixel. Good until the
   next ft_letter call. */
typedef struct {
    const u8 *bits;
    i32 w, h, left, top, advance;
} ft_glyph;

/* The letter as it falls `quarter` quarters (0-3) of a pixel right of a
   whole one: small text is evenly spaced only if its letters may stand
   between pixels. */
void ft_letter(const ft_font *f, u32 codepoint, int quarter, ft_glyph *out);

/* FT_Library, untyped so that this header needs no FreeType. */
void *ft_library(void);

#endif /* RP_FT_INTERNAL_H */
