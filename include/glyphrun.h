/* SPDX-License-Identifier: LGPL-2.1-or-later */
#ifndef RP_GLYPHRUN_H
#define RP_GLYPHRUN_H

#include "types.h"
#include "platform.h"

/* Text in a script the machine's fonts lack, drawn from retroplat's own
   glyphs -- Greek and Cyrillic (tools/greek_glyphs.txt and
   tools/cyrillic_glyphs.txt, drawn in the style of the ST's 8x16 and
   8x8 system fonts), and the wide characters, Japanese, from a file
   (wideglyph.h). For a backend, not the
   application: plat_draw_text and plat_measure_text hand their text to
   rp_glyphrun_text when rp_glyphrun_needed says it has such characters.

   A character the script shares with Latin by shape (a Greek capital
   A, B, E ... and omicron, the Cyrillic A, B, E ... a, e, o) is the
   Latin letter in the face in use; the
   rest is a glyph of ours, scaled by whole pixels to the face's cell,
   with its accent drawn over it or, for a capital, its tonos before it.
   What the face draws itself goes through the backend's callback in
   runs, so its own kerning and spacing are kept. Glyphs are drawn with
   plat_draw_mono, in bands a small buffer holds.

   The ST predates this and keeps its own run walker (its printers size
   glyphs to the face's capitals, which needs the VDI), but draws with
   rp_gk_draw and the tables here. A script is a drawing file and a map
   in tools/make_script_glyphs.py, which puts every script into the one
   set of tables below. */

/* What draws one character: base, a character of the face (Unicode),
   when glyph is 0; glyph, over and pre, a glyph number plus one, or 0:
   the glyph itself, one drawn over it, one drawn before it. */
typedef struct { u16 cp; u16 base; u8 glyph; u8 over; u8 pre; u8 pad_; } rp_gk_char;

extern const u8 rp_gk_advance[];          /* source pixels; 0 for an overlay */
extern const u8 rp_gk_rows16[][16];       /* row 0 the cell's top, baseline row 13 */
extern const u8 rp_gk_rows8[][9];         /* from the row above the cell, baseline row 6 */
extern const rp_gk_char rp_gk_chars[];    /* by cp */
extern const u16 rp_gk_char_count;

/* What draws cp, or NULL when retroplat has nothing for it. */
const rp_gk_char *rp_gk_find(u32 cp);

/* How a glyph's source pixels land on the device:
   big    the 8x16 drawings rather than the 8x8;
   rows   source rows, 16 or 9;
   dh     device rows they span;
   w8     device pixels 8 source columns span;
   base   the device row, from the glyph's top, its baseline is on;
   px     one source pixel's height: an underline's drop and thickness;
   bold   how far right the second, emboldening, stroke goes;
   thin   strokes a source pixel wide, not two: a run of two pixels in a
          row drawn as one, for a face of hairline strokes (the Mac's,
          an Amiga disk font) beside which the ST-cut glyphs look bold;
   prop   spaced by ink, not by cell: a glyph advances its inked columns
          and one blank one, its blank left columns taken off, for a
          proportional face, beside which a whole 8-column cell left a
          gap in a word at every narrow letter (an iota most). */
typedef struct {
    wp_bool big;
    i32 rows, dh, w8, base, px, bold;
    wp_bool thin;
    wp_bool prop;
} rp_gk_geom;

/* On a screen: the 8x16 drawings from a 12-pixel cell up and the 8x8
   below, every source pixel s x s device pixels, s whole and the nearest
   fit to the cell, so strokes stay even beside a bitmap font's. */
void rp_gk_screen_geometry(i32 cellh, rp_gk_geom *gm);

/* The same, sized by the face's capitals instead (cap pixels tall): the
   drawings and whole scale whose capitals come nearest -- 7 source rows
   at 8x8, 12 at 8x16. For a face with room above its capitals, as the
   Mac's have, where sizing to the cell drew Greek capitals a quarter
   taller than the Latin beside them. */
void rp_gk_cap_geometry(i32 cap, rp_gk_geom *gm);

/* A glyph's advance in device pixels; gi is 0-based. With prop, its
   ink and a column (rp_gk_draw takes its blank left columns off). */
i32 rp_gk_advance_px(const rp_gk_geom *gm, u8 gi);

/* Glyph gi (0-based) at x, its baseline on y, leaning when italic as a
   skewed font leans: a pixel right for every two rows above the
   baseline, left below it. */
void rp_gk_draw(plat_gc *gc, u8 gi, const rp_gk_geom *gm, wp_bool italic,
                i32 x, i32 y, u8 r, u8 g, u8 b);

/* A wide character (wideglyph.h): its advance, two of gm's cells, the
   same bold or not; and the character drawn at x, its baseline on y,
   from WPCJK.FNT, or an empty box when the file does not have it. At an
   8x8 geometry its rows are taken in pairs, 16 columns by 8 rows: the
   8-row cells are the machines' whose pixels are twice as tall as wide
   (the ST's medium resolution, the Amiga's hires without interlace),
   where that is its own shape. */
i32 rp_wide_advance_px(const rp_gk_geom *gm);
void rp_wide_draw(plat_gc *gc, u32 cp, const rp_gk_geom *gm, wp_bool italic,
                  i32 x, i32 y, u8 r, u8 g, u8 b);

/* n wide characters side by side from x: on a screen's 16-row cell,
   unscaled and upright, as one bitmap and one plat_draw_mono; otherwise
   one by one. */
void rp_wide_draw_run(plat_gc *gc, const u32 *cps, u32 n, const rp_gk_geom *gm, wp_bool italic,
                      i32 x, i32 y, u8 r, u8 g, u8 b);

/* The backend's face, for rp_glyphrun_text. `text` is n characters of
   the face's own encoding; with draw it draws them at x, baseline y;
   either way it answers their width in pixels. `native` answers the
   face's byte for a character, or 0 when it has none. */
typedef struct {
    i32 (*text)(void *ctx, const char *bytes, u32 n, i32 x, i32 y, wp_bool draw);
    u8 (*native)(void *ctx, u32 cp);
    void *ctx;
    i32 cellh;       /* the face's cell height in pixels */
    i32 cap;         /* its capitals' height, or 0 to size by cellh */
    i32 glyph_dy;    /* added to y for a glyph: -1 where the face's ink sits
                        above the pen's row (QuickDraw), 0 where on it */
    wp_bool thin;    /* rp_gk_geom's thin */
    wp_bool prop;    /* rp_gk_geom's prop: the face is proportional */
    wp_bool tall_px; /* the screen's pixels are about twice as tall as wide
                        (an Amiga's 640x256): a wide character is then its
                        rows in pairs, 16 columns by 8, to look square */
    u32 style;       /* PLAT_STYLE_* */
    /* How many pixels the face's byte inks above the baseline, or NULL
       (or 0) when not known. With it, a mark over one of the face's own
       letters (Cyrillic Yo's diaeresis over its E) sits just above that
       letter's ink: placed by retroplat's own letters' height instead,
       it fell inside a capital taller than they are, and vanished. */
    i32 (*ink_above)(void *ctx, u8 byte);
} rp_glyphrun_face;

/* Whether utf8 has a character rp_glyphrun_text draws with a glyph. */
wp_bool rp_glyphrun_needed(const u8 *utf8, u32 len);

/* Draws utf8 at x, baseline y (gc NULL: measures only) and answers its
   width in pixels. A character neither the face nor retroplat has is
   the face's '?'. */
i32 rp_glyphrun_text(plat_gc *gc, const rp_glyphrun_face *face, i32 x, i32 y,
                     const u8 *utf8, u32 len, u8 r, u8 g, u8 b);

/* How far a wide character rp_glyphrun_text draws in face reaches above
   its baseline and below it, in pixels: what plat_font_metrics'
   wide_ascent and wide_descent are made of. */
void rp_glyphrun_wide_extent(const rp_glyphrun_face *face, i32 *above, i32 *below);

#endif /* RP_GLYPHRUN_H */
