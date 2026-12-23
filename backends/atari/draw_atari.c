/* SPDX-License-Identifier: LGPL-2.1-or-later */
#include <stddef.h>
#include <string.h>
#include "platform.h"
#include "utf8.h"
#include "metrics_atari_internal.h"
#include "glyphrun.h"
#include "wideglyph.h"

/* The Atari ST character set's upper half, as Unicode: 0x80 + i shows
   g_atari_hi[i]; 0 for a code not mapped here (the Hebrew block 0xC2-0xDC
   and a few symbols whose glyphs could not be checked), which leaves its
   character to utf8_ascii_fallback. The Latin-1 half agrees with
   EmuTOS's own latin1-to-atarist table (tools/bug.c, read as a
   specification); the rest is the standard ST set -- Greek, maths, the
   ligatures. */
static const u16 g_atari_hi[128] = {
    0x00C7, 0x00FC, 0x00E9, 0x00E2, 0x00E4, 0x00E0, 0x00E5, 0x00E7,   /* 80 */
    0x00EA, 0x00EB, 0x00E8, 0x00EF, 0x00EE, 0x00EC, 0x00C4, 0x00C5,
    0x00C9, 0x00E6, 0x00C6, 0x00F4, 0x00F6, 0x00F2, 0x00FB, 0x00F9,   /* 90 */
    0x00FF, 0x00D6, 0x00DC, 0x00A2, 0x00A3, 0x00A5, 0x00DF, 0x0192,
    0x00E1, 0x00ED, 0x00F3, 0x00FA, 0x00F1, 0x00D1, 0x00AA, 0x00BA,   /* A0 */
    0x00BF, 0,      0x00AC, 0x00BD, 0x00BC, 0x00A1, 0x00AB, 0x00BB,
    0x00E3, 0x00F5, 0x00D8, 0x00F8, 0x0153, 0x0152, 0x00C0, 0x00C3,   /* B0 */
    0x00D5, 0x00A8, 0x00B4, 0x2020, 0x00B6, 0x00A9, 0x00AE, 0x2122,
    0x0133, 0x0132, 0,      0,      0,      0,      0,      0,        /* C0 */
    0,      0,      0,      0,      0,      0,      0,      0,
    0,      0,      0,      0,      0,      0,      0,      0,        /* D0 */
    0,      0,      0,      0,      0,      0x00A7, 0,      0x221E,
    0x03B1, 0x03B2, 0x0393, 0x03C0, 0x03A3, 0x03C3, 0x00B5, 0x03C4,   /* E0 */
    0x03A6, 0x0398, 0x03A9, 0x03B4, 0,      0,      0x2208, 0x2229,
    0x2261, 0x00B1, 0x2265, 0x2264, 0,      0,      0x00F7, 0x2248,   /* F0 */
    0x00B0, 0x2022, 0x00B7, 0x221A, 0x207F, 0x00B2, 0x00B3, 0x00AF
};

/* The scripts' tables (glyphrun.h, from tools/make_script_glyphs.py): what
   draws cp, or NULL when retroplat has nothing for it. */
typedef rp_gk_char gk_char;
#define gk_find rp_gk_find

/* A lookalike's character (Unicode) in the Atari set. */
static u8 atari_byte(u32 cp)
{
    u32 k;

    if (cp < 0x80) return (u8)cp;
    for (k = 0; k < 128 && g_atari_hi[k] != cp; k++) {}
    return k < 128 ? (u8)(0x80 + k) : (u8)'?';
}

/* Unicode to the Atari set: ASCII as itself, a Greek capital the shape
   of a Latin one as that Latin one, the upper half through g_atari_hi
   above, and a character the set lacks as utf8_ascii_fallback's nearest
   plain one; only one with none becomes '?', counted in *unmapped_count.
   Text drawn in a document gets the rest of Greek too (atari_text_run);
   this is what a dialog, a menu or the clipboard can show. */
wp_status plat_utf8_to_native(const u8 *utf8, u32 len,
                               u8 *out, u32 out_cap, u32 *out_len,
                               u32 *unmapped_count)
{
    u32 pos = 0;
    u32 written = 0;
    u32 unmapped = 0;

    if (utf8 == NULL || out == NULL) return WP_ERR;

    while (pos < len && written < out_cap) {
        u32 cp;
        u32 n = utf8_decode(utf8 + pos, len - pos, &cp);

        if (n == 0) {
            out[written++] = '?';
            unmapped++;
            pos++;
            continue;
        }

        if (cp <= 0x7F) {
            out[written++] = (u8)cp;
        } else if (gk_find(cp) != NULL && gk_find(cp)->glyph == 0 && gk_find(cp)->over == 0 &&
                   gk_find(cp)->pre == 0) {
            out[written++] = atari_byte(gk_find(cp)->base);   /* a Latin lookalike: few enough to look up again */
        } else {
            u32 k;
            for (k = 0; k < 128 && g_atari_hi[k] != cp; k++) {}
            if (k < 128) {
                out[written++] = (u8)(0x80 + k);   /* the Atari set has it */
            } else {
                u8 f = utf8_ascii_fallback(cp);   /* the nearest plain character, if any */
                out[written++] = f != 0 ? f : (u8)'?';
                if (f == 0) unmapped++;
            }
        }
        pos += n;
    }

    if (out_len) *out_len = written;
    if (unmapped_count) *unmapped_count = unmapped;
    return WP_OK;
}

/* The other way, for keyboard, clipboard and file input: a German or
   French keyboard's accented keys arrive as the set's upper-half codes,
   which g_atari_hi turns into their characters; an unmapped one is '?'. */
wp_status plat_native_to_utf8(const u8 *native, u32 len,
                               u8 *out, u32 out_cap, u32 *out_len)
{
    u32 i;
    u32 written = 0;

    if (native == NULL || out == NULL) return WP_ERR;

    for (i = 0; i < len && written < out_cap; i++) {
        u32 cp = native[i] <= 0x7F ? native[i] : g_atari_hi[native[i] - 0x80];
        u8 enc[4];
        u32 n;
        if (cp == 0) cp = '?';
        n = utf8_encode(cp, enc);
        if (written + n > out_cap) break;
        memcpy(out + written, enc, n);
        written += n;
    }

    if (out_len) *out_len = written;
    return WP_OK;
}

/* r,g,b -> a VDI pen: the nearest in the real palette on a screen of
   16 colors or more, white or black below that (atari_nearest_pen). */
static short rgb_to_vdi_color(u8 r, u8 g, u8 b)
{
    return atari_nearest_pen(r, g, b);
}

/* ---- Text, with the Greek the ST's font lacks ----------------------
   The ST's system font has a Greek block, but at 8x16 it sits two rows
   above the Latin letters' baseline (it was drawn for mathematics), and
   it lacks most of the alphabet. So Greek is drawn from glyphrun.h's glyphs
   wherever a document's text is: a capital the shape of a Latin one is
   that Latin one in the font in use, everything else a glyph of ours,
   scaled to the font's cell, with its tonos or dialytika drawn over it.
   The text is walked in runs: what the font has goes to v_gtext (or
   vqt_extent, measuring) in one call, a glyph of ours by itself. */

/* The geometry and the drawing are glyphrun.h's; how the ST sizes a
   glyph on a printer is its own (gk_geometry). */
typedef rp_gk_geom gk_geom;
#define gk_adv rp_gk_advance_px
#define gk_draw rp_gk_draw

/* The geometry for a font whose cell is cellh device pixels, on vdi,
   its face selected. On a screen, 8x16 from a 12-pixel cell up and 8x8
   below, scaled by whole pixels to the nearest fit. On a printer, 8x16
   with its capitals (12 source rows) the height of the face's: drawn to
   the cell, SpeedoGDOS's Swiss had Greek a third taller than its own
   letters, its cell having room above its capitals that the ST font's
   does not. The capitals' height is the ascent line (vqt_fontinfo's
   distances[3]), which GEM defines as their top -- except where a face
   puts its half, ascent and top lines all at one height, as SpeedoGDOS
   5's do (23 of a 30-pixel cell at 12 points on the FX80): that is the
   tallest glyph's top, near the em, and a Latin capital is about three
   quarters of it (Swiss's digits measured on the FX80's printout, within
   3%). */
static void gk_geometry(VdiHdl vdi, short cellh, gk_geom *gm)
{
    i32 um_x, um_y;

    if (atari_measuring_printer(&um_x, &um_y) && um_x > 0 && um_y > 0 && cellh > 0) {
        short minade, maxade, maxw, dist[5], eff[3];
        i32 cap;
        dist[2] = dist[3] = dist[4] = 0;
        vqt_fontinfo(vdi, &minade, &maxade, dist, &maxw, eff);
        if (dist[3] <= 0 || dist[3] >= cellh) cap = ((i32)cellh * 9 + 8) / 16;
        else if (dist[2] == dist[3] && dist[4] == dist[3]) cap = ((i32)dist[3] * 3 + 2) / 4;
        else cap = dist[3];
        gm->big = WP_TRUE;
        gm->rows = 16;
        gm->dh = (cap * 16 + 6) / 12;
        gm->base = (14 * gm->dh + 8) / 16 - 1;
        /* 8 source columns are half the cell's height on the ST's
           square pixels: so many microns, in this printer's pixels. */
        gm->w8 = (gm->dh * um_y + um_x) / (2 * um_x);
        if (gm->w8 < 1) gm->w8 = 1;
        if (gm->w8 > 8 * 32) gm->w8 = 8 * 32;
        gm->px = (gm->dh + 8) / 16;
        if (gm->px < 1) gm->px = 1;
        gm->bold = (gm->w8 + 4) / 8;
        if (gm->bold < 1) gm->bold = 1;
        /* A printer face's strokes are a tenth or so of its capitals'
           height; the ST-cut glyphs' are a sixth, and printed beside
           Swiss they came out twice its weight (NB15 at 180 dpi):
           drawn a source pixel wide, as on the Mac's and the Amiga's
           disk fonts. */
        gm->thin = WP_TRUE;
        /* A printer face is proportional (Swiss, Dutch). */
        gm->prop = WP_TRUE;
        return;
    }
    rp_gk_screen_geometry((i32)cellh, gm);
}

/* The width vqt_extent gives text, in pixels -- upright: a slanted
   glyph leans over its neighbour and advances by the upright width,
   while vqt_extent counts the lean as well, which left a gap after every
   italic run. The font's own effects are put back after. */
static i32 extent_px(VdiHdl vdi, const atari_font *af, const char *text)
{
    short extent[8];
    short min_x, max_x;
    u32 i;
    wp_bool italic = (wp_bool)((af->style_flags & PLAT_STYLE_ITALIC) != 0);

    if (text[0] == '\0') return 0;
    if (italic) atari_set_effects(vdi, af, WP_TRUE);
    vqt_extent(vdi, (char *)text, extent);
    if (italic) atari_set_effects(vdi, af, WP_FALSE);
    min_x = max_x = extent[0];
    for (i = 2; i <= 6; i += 2) {
        if (extent[i] < min_x) min_x = extent[i];
        if (extent[i] > max_x) max_x = extent[i];
    }
    return (i32)(max_x - min_x);
}

#define GK_WIDE_MAX 40      /* wide characters drawn in one go: a line's worth */

i32 atari_text_run(VdiHdl vdi, plat_gc *gc, const atari_font *af, short cellh,
                   i32 x, i32 y, const u8 *utf8, u32 len, u8 r, u8 g, u8 b)
{
    char seg[128];
    u32 seg_n = 0, pos = 0;
    u32 wide[GK_WIDE_MAX], wide_n = 0;
    i32 x0 = x;
    gk_geom gm;
    wp_bool bold = (wp_bool)((af->style_flags & PLAT_STYLE_BOLD) != 0);
    wp_bool under = (wp_bool)((af->style_flags & PLAT_STYLE_UNDERLINE) != 0);
    wp_bool italic = (wp_bool)((af->style_flags & PLAT_STYLE_ITALIC) != 0);

    gk_geometry(vdi, cellh, &gm);

#define GK_FLUSH() do { \
        if (seg_n > 0) { \
            seg[seg_n] = '\0'; \
            if (gc != NULL) v_gtext(vdi, (short)x, (short)y, seg); \
            x += extent_px(vdi, af, seg); \
            seg_n = 0; \
        } \
    } while (0)
#define GK_WIDE_FLUSH() do { \
        if (wide_n > 0) { \
            i32 ww = rp_wide_advance_px(&gm) * (i32)wide_n; \
            if (gc != NULL) { \
                rp_wide_draw_run(gc, wide, wide_n, &gm, italic, x, y, r, g, b); \
                if (bold) rp_wide_draw_run(gc, wide, wide_n, &gm, italic, x + gm.bold, y, r, g, b); \
                if (under) (void)plat_fill_rect(gc, x, y + gm.px, ww, gm.px, r, g, b); \
            } \
            x += ww; \
            wide_n = 0; \
        } \
    } while (0)

    while (pos < len) {
        u32 cp;
        u32 n = utf8_decode(utf8 + pos, len - pos, &cp);
        const gk_char *e;

        if (n == 0) { cp = '?'; n = 1; }
        if (rp_wide_is(cp)) {
            /* Japanese: two cells, from WPCJK.FNT (wideglyph.h), a run
               of them drawn together (rp_wide_draw_run). */
            GK_FLUSH();
            if (wide_n == GK_WIDE_MAX) GK_WIDE_FLUSH();
            wide[wide_n++] = cp;
            pos += n;
            continue;
        }
        GK_WIDE_FLUSH();
        e = gk_find(cp);
        if (e == NULL || (e->glyph == 0 && e->over == 0 && e->pre == 0)) {
            u8 one = 0;
            u32 got = 0;
            if (e != NULL) one = atari_byte(e->base);
            else (void)plat_utf8_to_native(utf8 + pos, n, &one, 1, &got, NULL);
            if (e == NULL && got == 0) one = '?';
            if (seg_n + 1 >= sizeof(seg)) GK_FLUSH();
            seg[seg_n++] = (char)one;
        } else {
            i32 w, cx;
            GK_FLUSH();
            if (e->pre != 0) {
                i32 pw = gk_adv(&gm, (u8)(e->pre - 1));
                if (gc != NULL) gk_draw(gc, (u8)(e->pre - 1), &gm, italic, x, y, r, g, b);
                if (gc != NULL && under) (void)plat_fill_rect(gc, x, y + gm.px, pw, gm.px, r, g, b);
                x += pw;
            }
            cx = x;
            if (e->glyph != 0) {
                w = gk_adv(&gm, (u8)(e->glyph - 1)) + (bold ? gm.bold : 0);
                if (gc != NULL) {
                    gk_draw(gc, (u8)(e->glyph - 1), &gm, italic, x, y, r, g, b);
                    if (bold) gk_draw(gc, (u8)(e->glyph - 1), &gm, italic, x + gm.bold, y, r, g, b);
                    if (under) (void)plat_fill_rect(gc, x, y + gm.px, w, gm.px, r, g, b);
                }
            } else {
                char one[2];
                one[0] = (char)atari_byte(e->base);
                one[1] = '\0';
                w = extent_px(vdi, af, one);
                if (gc != NULL) v_gtext(vdi, (short)x, (short)y, one);
            }
            if (e->over != 0 && gc != NULL) {
                i32 ox = cx + (w - gm.w8) / 2;
                gk_draw(gc, (u8)(e->over - 1), &gm, italic, ox, y, r, g, b);
                if (bold) gk_draw(gc, (u8)(e->over - 1), &gm, italic, ox + gm.bold, y, r, g, b);
            }
            x = cx + w;
        }
        pos += n;
    }
    GK_WIDE_FLUSH();
    GK_FLUSH();
#undef GK_FLUSH
#undef GK_WIDE_FLUSH
    return x - x0;
}

wp_status plat_draw_text(plat_gc *gc, plat_font *f, i32 x, i32 y,
                          const u8 *utf8, u32 len, u8 r, u8 g, u8 b)
{
    atari_gc *agc = (atari_gc *)gc;
    const atari_font *af = (const atari_font *)f;
    short cellh;

    if (agc == NULL || af == NULL) return WP_ERR;

    /* v_gtext draws with ITS OWN handle's (agc->vdi) current text
       attributes -- a real, distinct handle from g_metrics_vdi, which
       is what plat_measure_text/plat_font_metrics_get select during
       layout (VDI text attributes are per-workstation-handle, not
       global). This was NOT actually reaching a different result in
       practice on the real/EmuTOS environments tested (both handles
       reported the identical selected font, so this alone isn't what
       causes the ST-High rendering issue documented in
       docs/atari-platform.md's own ST-High section) -- but it's still
       the only correct way to guarantee agc->vdi draws at the font
       plat_font_open was actually asked for, rather than relying on
       both handles coincidentally agreeing, so it stays.
       It also keeps a printer alive: under SpeedoGDOS on TOS 1.62,
       2.06 and 3.06, v_gtext on a printer workstation before any
       vst_font bus-errors in the ROM (Hatari, 2026-11-15; vst_font(h, 1)
       first, then either vst_point or vst_height, prints cleanly). */
    cellh = atari_select_font(agc->vdi, af);
    vst_color(agc->vdi, rgb_to_vdi_color(r, g, b));
    /* Transparent: in replace mode v_gtext paints each character cell's
       background, which punched white holes in a paragraph's shading.
       Every caller clears behind its text first. */
    vswr_mode(agc->vdi, MD_TRANS);
    (void)atari_text_run(agc->vdi, gc, af, cellh, x, y, utf8, len, r, g, b);
    vswr_mode(agc->vdi, MD_REPLACE);
    return WP_OK;
}

wp_status plat_fill_rect(plat_gc *gc, i32 x, i32 y, i32 w, i32 h,
                          u8 r, u8 g, u8 b)
{
    atari_gc *agc = (atari_gc *)gc;
    short pxy[4];

    if (agc == NULL) return WP_ERR;

    pxy[0] = (short)x;
    pxy[1] = (short)y;
    pxy[2] = (short)(x + w - 1);
    pxy[3] = (short)(y + h - 1);

    vsf_interior(agc->vdi, FIS_SOLID);
    vsf_color(agc->vdi, rgb_to_vdi_color(r, g, b));
    v_bar(agc->vdi, pxy);
    return WP_OK;
}

/* VDI's fill patterns: style 1 to 7 of FIS_PATTERN are dither densities
   from about 1/8 to 7/8, 8 solid -- on a screen or a printer workstation
   alike, so shading prints as it shows. */
wp_status plat_fill_shade(plat_gc *gc, i32 x, i32 y, i32 w, i32 h, u8 percent)
{
    atari_gc *agc = (atari_gc *)gc;
    short pxy[4];
    short style;

    if (agc == NULL) return WP_ERR;
    if (w <= 0 || h <= 0 || percent == 0) return WP_OK;
    style = (short)(((i32)percent * 8 + 50) / 100);
    if (style < 1) style = 1;
    if (style > 8) style = 8;
    pxy[0] = (short)x;
    pxy[1] = (short)y;
    pxy[2] = (short)(x + w - 1);
    pxy[3] = (short)(y + h - 1);
    /* A polygon filled by spans on a printer (polys_by_spans) comes here
       a row at a time, and SpeedoGDOS's FX80 prints nothing for a
       one-row pattern bar (a solid one prints): its patterned bars seem
       to stop short of their last row. Such a row goes two rows tall. */
    if (agc->polys_by_spans && h == 1) pxy[3] = (short)(y + 1);
    vsf_interior(agc->vdi, FIS_PATTERN);
    vsf_style(agc->vdi, style);
    vsf_color(agc->vdi, G_BLACK);
    vswr_mode(agc->vdi, MD_TRANS);
    /* v_bar outlines its fill when the perimeter is on: invisible on a
       solid fill, a rule around every shaded paragraph on a pattern. */
    vsf_perimeter(agc->vdi, 0);
    v_bar(agc->vdi, pxy);
    vsf_perimeter(agc->vdi, 1);
    vswr_mode(agc->vdi, MD_REPLACE);
    vsf_interior(agc->vdi, FIS_SOLID);
    return WP_OK;
}

/* Vector drawing (platform.h). VDI fills a polygon natively; some VDIs
   take no more than 128 points a call, so a longer one goes by spans.
   A mid grey takes the pattern plat_fill_shade would, with the perimeter
   off, so it survives a mono screen and a printer alike. Lines wider
   than a pixel are drawn as polygons: SpeedoGDOS's FX80 driver wrote to
   address 0 on vsl_width 3 under Hatari, and a polygon gives every
   driver the same joints and ends. That driver's v_fillarea writes to
   address 0 too (2026-11-10, likely the same fault): a gc can ask for
   polygons by spans instead (atari_gc.polys_by_spans). */
#define ATARI_POLY_MAX 128
static short g_poly_pxy[ATARI_POLY_MAX * 2];

wp_status plat_fill_polygon(plat_gc *gc, const i32 *xy, u16 n, u8 r, u8 g, u8 b)
{
    atari_gc *agc = (atari_gc *)gc;
    /* Below 16 colours -- mono, Medium, a printer -- every mid colour is
       a pattern by its brightness; above, only a grey. */
    u8 grey = atari_screen_max_colors() < 16 ? plat_luma_percent(r, g, b) : plat_grey_percent(r, g, b);
    u16 i;

    if (agc == NULL) return WP_ERR;
    if (n < 3) return WP_OK;
    if (n > ATARI_POLY_MAX || agc->polys_by_spans) return plat_polygon_by_spans(gc, xy, n, r, g, b, grey);
    for (i = 0; i < n * 2; i++) g_poly_pxy[i] = (short)xy[i];
    if (grey != 0) {
        short style = (short)(((i32)grey * 8 + 50) / 100);
        if (style < 1) style = 1;
        if (style > 8) style = 8;
        vsf_interior(agc->vdi, FIS_PATTERN);
        vsf_style(agc->vdi, style);
        vsf_color(agc->vdi, G_BLACK);
        vswr_mode(agc->vdi, MD_TRANS);
    } else {
        vsf_interior(agc->vdi, FIS_SOLID);
        vsf_color(agc->vdi, rgb_to_vdi_color(r, g, b));
    }
    vsf_perimeter(agc->vdi, 0);
    v_fillarea(agc->vdi, (short)n, g_poly_pxy);
    vsf_perimeter(agc->vdi, 1);
    vswr_mode(agc->vdi, MD_REPLACE);
    vsf_interior(agc->vdi, FIS_SOLID);
    return WP_OK;
}

wp_status plat_draw_polyline(plat_gc *gc, const i32 *xy, u16 n, i32 width,
                             u8 r, u8 g, u8 b)
{
    atari_gc *agc = (atari_gc *)gc;
    u16 at = 0;

    if (agc == NULL) return WP_ERR;
    if (n < 2) return WP_OK;
    if (width > 1) return plat_polyline_by_polygons(gc, xy, n, width, r, g, b);
    vsl_width(agc->vdi, 1);
    vsl_type(agc->vdi, 1);
    vsl_color(agc->vdi, rgb_to_vdi_color(r, g, b));
    /* In pieces of 128 points, each starting where the last ended. */
    while (at + 1 < n) {
        u16 k = (u16)(n - at > ATARI_POLY_MAX ? ATARI_POLY_MAX : n - at), i;
        for (i = 0; i < k * 2; i++) g_poly_pxy[i] = (short)xy[at * 2 + i];
        v_pline(agc->vdi, (short)k, g_poly_pxy);
        at = (u16)(at + k - 1);
    }
    return WP_OK;
}

/* M15 Phase 5b: real ST VDI raster-copy blit. Two hard, ST-specific
   constraints shape this (see docs/atari-platform.md and this
   milestone's own research):

   (1) The picture arrives as packed nibbles (docs/formats/offload-
   protocol.md's OFFLOAD_IMAGE). It is drawn as one 1-plane mask per
   colour, each through vrt_cpyfm in that colour's pen. A 1-plane MFDB
   reads the same in every VDI and every screen mode -- ST planes, a
   Falcon's or a graphics card's chunky or true-colour screen -- where a
   multi-plane device-format MFDB is only right on the ST's own
   interleaved planes (it was until 2026-12-20, and would have drawn
   garbage on an ATW800 or a Falcon in 256 colours).

   (2) The ST's palette is a small, GLOBAL, hardware-indexed table
   (vs_color reprograms real palette registers by index) -- unlike
   Amiga's per-request ObtainBestPen, which allocates from a shared but
   independent pen pool. Indices 0/1 already carry the G_WHITE/G_BLACK
   this backend's own plat_draw_text/plat_fill_rect use for every other
   on-screen pixel (rgb_to_vdi_color) -- reprogramming them would
   recolor existing text/UI everywhere on screen, not just this image's
   box. So this permanently reserves pens 0/1 and only ever programs
   pens 2..(colors-1) for image content. The real color count (2 mono/
   4 Medium/16 Low) is queried at runtime via atari_screen_max_colors()
   (VDI's own work_out[13], the same call metrics_atari.c already makes
   for DPI) rather than assumed -- do_insert_image already sized its
   OFFLOAD_IMAGE request against this same real budget. A genuinely
   mono (2-color) screen has no spare pen at all once 0/1 are reserved,
   so there the picture is dithered to black and white instead
   (draw_image_mono, above). */
/* A picture with more colours than the screen has pens to spare (none on a
   two-colour screen, two in ST Medium): dithered to black and white instead, as the Mac draws its pictures -- a 4x4 ordered
   (Bayer) pattern over each colour's brightness, the black pixels drawn as
   one mask in pen 1 and the white left as the page. Until 2026-12-23 a
   mono ST drew only the picture's frame, which is every picture on the
   1MB baseline machine with an SM124, and in Medium only the pixels in
   the picture's first two colours. */
static wp_status draw_image_mono(atari_gc *agc, i32 x, i32 y, i32 w, i32 h,
                                 const u8 *pixels, i32 src_width_px, i32 src_height_px,
                                 const u8 palette[][3], u8 palette_count)
{
    static const u8 k_bayer[4][4] = {
        {  0,  8,  2, 10 }, { 12,  4, 14,  6 }, {  3, 11,  1,  9 }, { 15,  7, 13,  5 }
    };
    u8 level[16];   /* 0 black .. 16 white, per palette entry */
    i32 wdwidth, px, py;
    u32 mask_words, src_row_bytes;
    u16 *mask;
    wp_bool any = WP_FALSE;
    MFDB src_mfdb, dst_mfdb;
    short pxy[8], pens[2];
    u8 i;

    for (i = 0; i < palette_count; i++) {
        u32 lum = ((u32)palette[i][0] * 30u + (u32)palette[i][1] * 59u + (u32)palette[i][2] * 11u) / 100u;
        level[i] = (u8)((lum * 16u + 127u) / 255u);
    }
    wdwidth = (src_width_px + 15) / 16;
    mask_words = (u32)wdwidth * (u32)src_height_px;
    mask = (u16 *)mem_alloc(mask_words * (u32)sizeof(u16));
    if (mask == NULL) return WP_NOMEM;
    memset(mask, 0, mask_words * (u32)sizeof(u16));
    src_row_bytes = ((u32)src_width_px + 1u) / 2u;

    for (py = 0; py < src_height_px; py++) {
        const u8 *src_row = pixels + (u32)py * src_row_bytes;
        u8 *mask_row = (u8 *)mask + (u32)py * (u32)wdwidth * 2u;

        for (px = 0; px < src_width_px; px++) {
            u8 byte = src_row[px / 2];
            u8 nibble = (u8)((px % 2 == 0) ? (byte >> 4) : (byte & 0x0F));

            if (nibble >= palette_count) nibble = 0;
            if (level[nibble] > k_bayer[py & 3][px & 3]) continue;   /* light enough: page */
            mask_row[px / 8] = (u8)(mask_row[px / 8] | (0x80u >> (px % 8)));
            any = WP_TRUE;
        }
    }
    if (any) {
        memset(&src_mfdb, 0, sizeof(src_mfdb));
        MFDB_SET_ADDR(src_mfdb, mask);
        src_mfdb.fd_w = (short)(wdwidth * 16);
        src_mfdb.fd_h = (short)src_height_px;
        src_mfdb.fd_wdwidth = (short)wdwidth;
        src_mfdb.fd_stand = 0;
        src_mfdb.fd_nplanes = 1;
        memset(&dst_mfdb, 0, sizeof(dst_mfdb));
        pxy[0] = 0;
        pxy[1] = 0;
        pxy[2] = (short)(src_width_px - 1);
        pxy[3] = (short)(src_height_px - 1);
        pxy[4] = (short)x;
        pxy[5] = (short)y;
        pxy[6] = (short)(x + w - 1);
        pxy[7] = (short)(y + h - 1);
        pens[0] = 1;   /* G_BLACK */
        pens[1] = 0;
        vrt_cpyfm(agc->vdi, MD_TRANS, pxy, &src_mfdb, &dst_mfdb, pens);
    }
    mem_free(mask);
    return WP_OK;
}

wp_status plat_draw_image(plat_gc *gc, i32 x, i32 y, i32 w, i32 h,
                           const u8 *pixels, i32 src_width_px, i32 src_height_px,
                           const u8 palette[][3], u8 palette_count)
{
    atari_gc *agc = (atari_gc *)gc;
    i32 colors, nplanes;
    i32 wdwidth;
    u8 pen_for[16];
    u8 i;
    i32 px, py;
    u16 *mask;
    u32 mask_words, src_row_bytes;
    MFDB src_mfdb, dst_mfdb;
    short pxy[8];

    if (agc == NULL || pixels == NULL) return WP_ERR;
    if (w <= 0 || h <= 0 || src_width_px <= 0 || src_height_px <= 0) return WP_ERR;
    if (palette_count < 1 || palette_count > 16) return WP_ERR;

    colors = atari_screen_max_colors();
    nplanes = 0;
    while ((1L << nplanes) < colors && nplanes < 8) nplanes++;
    /* Fewer spare pens than the picture has colours -- none on a mono
       screen, two in ST Medium: dither to black and white. Cutting the
       palette short instead drew every colour past the pens as entry 0,
       which left a 16-colour picture in Medium as its outline alone. */
    if (nplanes < 2 || (i32)palette_count > colors - 2) {
        return draw_image_mono(agc, x, y, w, h, pixels, src_width_px, src_height_px,
                               palette, palette_count);
    }

    for (i = 0; i < palette_count; i++) {
        short rgb[3];
        rgb[0] = (short)(((i32)palette[i][0] * 1000) / 255);
        rgb[1] = (short)(((i32)palette[i][1] * 1000) / 255);
        rgb[2] = (short)(((i32)palette[i][2] * 1000) / 255);
        vs_color(agc->vdi, (short)(i + 2), rgb);
        pen_for[i] = (u8)(i + 2);
    }
    atari_palette_taken(2, (short)palette_count);

    /* One 1-plane mask per colour, each drawn transparently in its pen:
       a 1-plane MFDB means the same to every VDI in every mode, where a
       multi-plane one in device format is the ST's interleaved planes and
       nothing else -- a graphics card's chunky or true-colour screen read
       it as garbage. */
    wdwidth = (src_width_px + 15) / 16;
    mask_words = (u32)wdwidth * (u32)src_height_px;
    mask = (u16 *)mem_alloc(mask_words * (u32)sizeof(u16));
    if (mask == NULL) return WP_NOMEM;
    src_row_bytes = ((u32)src_width_px + 1u) / 2u;

    memset(&src_mfdb, 0, sizeof(src_mfdb));
    MFDB_SET_ADDR(src_mfdb, mask);
    src_mfdb.fd_w = (short)(wdwidth * 16);
    src_mfdb.fd_h = (short)src_height_px;
    src_mfdb.fd_wdwidth = (short)wdwidth;
    src_mfdb.fd_stand = 0;
    src_mfdb.fd_nplanes = 1;
    memset(&dst_mfdb, 0, sizeof(dst_mfdb)); /* fd_addr=0 -> real screen, VDI fills in the rest */

    pxy[0] = 0;
    pxy[1] = 0;
    pxy[2] = (short)(src_width_px - 1);
    pxy[3] = (short)(src_height_px - 1);
    pxy[4] = (short)x;
    pxy[5] = (short)y;
    pxy[6] = (short)(x + w - 1);
    pxy[7] = (short)(y + h - 1);

    for (i = 0; i < palette_count; i++) {
        wp_bool any = WP_FALSE;
        short colors2[2];

        memset(mask, 0, mask_words * (u32)sizeof(u16));
        for (py = 0; py < src_height_px; py++) {
            const u8 *src_row = pixels + (u32)py * src_row_bytes;
            u8 *mask_row = (u8 *)mask + (u32)py * (u32)wdwidth * 2u;

            for (px = 0; px < src_width_px; px++) {
                u8 byte = src_row[px / 2];
                u8 nibble = (u8)((px % 2 == 0) ? (byte >> 4) : (byte & 0x0F));

                if (nibble >= palette_count) nibble = 0;
                if (nibble != i) continue;
                /* Bytes, not words: the leftmost pixel is bit 7 of the
                   first byte whatever the CPU's byte order. */
                mask_row[px / 8] = (u8)(mask_row[px / 8] | (0x80u >> (px % 8)));
                any = WP_TRUE;
            }
        }
        if (!any) continue;
        colors2[0] = (short)pen_for[i];
        colors2[1] = 0;
        vrt_cpyfm(agc->vdi, MD_TRANS, pxy, &src_mfdb, &dst_mfdb, colors2);
    }

    mem_free(mask);
    return WP_OK;
}

/* One vrt_cpyfm per icon, transparent: set pixels in the pen, clear
   ones untouched. A one-plane MFDB is the same in standard and device
   form, and the rows are already the VDI's words (big-endian, bit 15
   leftmost) on the ST. Clipped by hand to the caller's rectangle --
   raster copies ignore vs_clip. gem4xe's words are not the ST's byte
   order, so it draws run by run instead, as does a gc that asks for runs
   (atari_gc.mono_by_runs: a printer that prints no raster copy). */
wp_status plat_draw_mono(plat_gc *gc, i32 x, i32 y, i32 w, i32 h,
                         const u16 *rows, u32 row_words, u8 r, u8 g, u8 b)
{
#ifdef GEM4XE_APP_GEM_H
    return plat_mono_by_runs(gc, x, y, w, h, rows, row_words, r, g, b);
#else
    atari_gc *agc = (atari_gc *)gc;
    MFDB src, dst;
    short pxy[8];
    short colors[2];
    i32 sx = 0, sy = 0;

    if (agc == NULL || rows == NULL || row_words == 0) return WP_ERR;
    if (agc->mono_by_runs) return plat_mono_by_runs(gc, x, y, w, h, rows, row_words, r, g, b);
    if (w > (i32)(row_words * 16u)) w = (i32)(row_words * 16u);
    if (agc->clip_on) {
        i32 cx1 = agc->clip[0], cy1 = agc->clip[1], cx2 = agc->clip[2], cy2 = agc->clip[3];
        if (x < cx1) { sx = cx1 - x; w -= sx; x = cx1; }
        if (y < cy1) { sy = cy1 - y; h -= sy; y = cy1; }
        if (x + w - 1 > cx2) w = cx2 - x + 1;
        if (y + h - 1 > cy2) h = cy2 - y + 1;
    }
    if (w <= 0 || h <= 0) return WP_OK;

    memset(&src, 0, sizeof(src));
    MFDB_SET_ADDR(src, (void *)rows);
    src.fd_w = (short)(row_words * 16u);
    src.fd_h = (short)(sy + h);
    src.fd_wdwidth = (short)row_words;
    src.fd_stand = 0;
    src.fd_nplanes = 1;
    memset(&dst, 0, sizeof(dst));          /* fd_addr 0: the screen */

    pxy[0] = (short)sx;
    pxy[1] = (short)sy;
    pxy[2] = (short)(sx + w - 1);
    pxy[3] = (short)(sy + h - 1);
    pxy[4] = (short)x;
    pxy[5] = (short)y;
    pxy[6] = (short)(x + w - 1);
    pxy[7] = (short)(y + h - 1);
    colors[0] = rgb_to_vdi_color(r, g, b);
    colors[1] = 0;
    vrt_cpyfm(agc->vdi, MD_TRANS, pxy, &src, &dst, colors);
    return WP_OK;
#endif
}

void plat_gc_flush(plat_gc *gc)
{
    WP_UNUSED(gc);
}
