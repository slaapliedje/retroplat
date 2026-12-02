/* SPDX-License-Identifier: LGPL-2.1-or-later */
#include <string.h>
#include "glyphrun.h"
#include "utf8.h"

/* The glyph tables are src/script_glyphs.c, generated from
   tools/greek_glyphs.txt and tools/cyrillic_glyphs.txt by
   tools/make_script_glyphs.py. */

const rp_gk_char *rp_gk_find(u32 cp)
{
    u32 lo = 0, hi = rp_gk_char_count;

    /* Below the first (all of Latin) or past the last: no search. */
    if (cp < rp_gk_chars[0].cp || cp > rp_gk_chars[rp_gk_char_count - 1].cp) return NULL;
    while (lo < hi) {
        u32 mid = (lo + hi) / 2;
        if (rp_gk_chars[mid].cp == cp) return &rp_gk_chars[mid];
        if (rp_gk_chars[mid].cp < cp) lo = mid + 1; else hi = mid;
    }
    return NULL;
}

#define GK_MAX_SCALE 8

static void set_geometry(wp_bool big, i32 s, rp_gk_geom *gm)
{
    if (s < 1) s = 1;
    if (s > GK_MAX_SCALE) s = GK_MAX_SCALE;
    gm->big = big;
    gm->rows = big ? 16 : 9;
    gm->dh = gm->rows * s;
    gm->base = (big ? 14 : 8) * s - 1;
    gm->w8 = 8 * s;
    gm->px = s;
    gm->bold = 1;
    gm->thin = WP_FALSE;
    gm->prop = WP_FALSE;
}

/* A row with each run of exactly two pixels made one, its left: a
   two-pixel stroke becomes a hairline, a bar or a dot stays. */
static u8 thin_row(u8 bits)
{
    u8 out = bits;
    int c;

    for (c = 0; c < 7; c++) {
        u8 here = (u8)(0x80u >> c), next = (u8)(0x40u >> c);
        wp_bool before = (wp_bool)(c > 0 && (bits & (0x100u >> c)));
        wp_bool after = (wp_bool)(c < 6 && (bits & (0x20u >> c)));
        if ((bits & here) && (bits & next) && !before && !after) out = (u8)(out & ~next);
    }
    return out;
}

void rp_gk_screen_geometry(i32 cellh, rp_gk_geom *gm)
{
    wp_bool big = (wp_bool)(cellh >= 12);

    set_geometry(big, big ? (cellh + 8) / 16 : (cellh + 4) / 8, gm);
}

void rp_gk_cap_geometry(i32 cap, rp_gk_geom *gm)
{
    i32 s, best_s = 1, best_d = 0x7FFF;
    wp_bool best_big = WP_FALSE;
    int big;

    for (big = 0; big <= 1; big++) {
        for (s = 1; s <= GK_MAX_SCALE; s++) {
            i32 d = (big ? 12 : 7) * s - cap;
            if (d < 0) d = -d;
            if (d < best_d) { best_d = d; best_s = s; best_big = (wp_bool)big; }
        }
    }
    set_geometry(best_big, best_s, gm);
}

/* The first and last source columns glyph gi inks, as drawn (thinned
   or not); 0 and 7 for a glyph with no ink. */
static void ink_cols(const rp_gk_geom *gm, u8 gi, i32 *first, i32 *last)
{
    const u8 *src = gm->big ? rp_gk_rows16[gi] : rp_gk_rows8[gi];
    u8 all = 0;
    i32 i;

    for (i = 0; i < gm->rows; i++) all = (u8)(all | (gm->thin ? thin_row(src[i]) : src[i]));
    if (all == 0) { *first = 0; *last = 7; return; }
    for (*first = 0; !(all & (0x80u >> (u32)*first)); (*first)++) {}
    for (*last = 7; !(all & (0x80u >> (u32)*last)); (*last)--) {}
}

i32 rp_gk_advance_px(const rp_gk_geom *gm, u8 gi)
{
    i32 first, last;

    if (gm->prop && rp_gk_advance[gi] != 0) {
        ink_cols(gm, gi, &first, &last);
        return ((last - first + 2) * gm->w8 + 4) / 8;
    }
    return ((i32)rp_gk_advance[gi] * gm->w8 + 4) / 8;
}

/* The glyph bitmap, drawn a band of rows at a time: 4 KB, room for a
   screen glyph at 8x whole (128 rows of 8 words) and a band of a
   printer's bigger ones. */
#define GK_BUF_WORDS 2048
static u16 g_gk_bits[GK_BUF_WORDS];

void rp_gk_draw(plat_gc *gc, u8 gi, const rp_gk_geom *gm, wp_bool italic,
                i32 x, i32 y, u8 r, u8 g, u8 b)
{
    const u8 *src = gm->big ? rp_gk_rows16[gi] : rp_gk_rows8[gi];
    i32 w = gm->w8;                       /* the 8 source columns' width */
    i32 left = italic ? (gm->dh - gm->base) / 2 + 1 : 0;
    i32 full = italic ? w + left + gm->base / 2 + 1 : w;
    u32 wpr = (u32)(full + 15) / 16;
    i32 top = y - gm->base;
    i32 band, oy0, oy, px;

    if (wpr > GK_BUF_WORDS) return;
    if (gm->prop && rp_gk_advance[gi] != 0) {
        i32 first, last;
        ink_cols(gm, gi, &first, &last);
        x -= (first * w + 4) / 8;
    }
    band = (i32)(GK_BUF_WORDS / wpr);
    for (oy0 = 0; oy0 < gm->dh; oy0 += band) {
        i32 n = gm->dh - oy0 < band ? gm->dh - oy0 : band;
        wp_bool ink = WP_FALSE;
        for (oy = 0; oy < n; oy++) {
            u16 *row = g_gk_bits + (u32)oy * wpr;
            u8 bits = src[(oy0 + oy) * gm->rows / gm->dh];
            i32 lean = 0;
            memset(row, 0, wpr * sizeof(u16));
            if (gm->thin) bits = thin_row(bits);
            if (bits == 0) continue;
            ink = WP_TRUE;
            if (italic) {
                i32 d = gm->base - (oy0 + oy);
                lean = d >= 0 ? d / 2 : -((1 - d) / 2);
            }
            for (px = 0; px < w; px++) {
                if (bits & (0x80u >> (u32)(px * 8 / w))) {
                    i32 at = px + left + lean;
                    if (at >= 0 && at < full) row[at / 16] |= (u16)(0x8000u >> (u32)(at % 16));
                }
            }
        }
        if (ink) (void)plat_draw_mono(gc, x - left, top + oy0, full, n, g_gk_bits, wpr, r, g, b);
    }
}

/* A character the face draws: what it has, else retroplat's Latin
   lookalike, else the nearest plain character, else '?'. */
static u8 face_byte(const rp_glyphrun_face *face, u32 cp, const rp_gk_char *e)
{
    u8 one;

    if (e != NULL && e->glyph == 0 && e->over == 0 && e->pre == 0) cp = e->base;
    one = face->native(face->ctx, cp);
    if (one == 0) one = utf8_ascii_fallback(cp);
    return one != 0 ? one : (u8)'?';
}

static wp_bool drawn_by_glyph(const rp_gk_char *e)
{
    return (wp_bool)(e != NULL && (e->glyph != 0 || e->over != 0 || e->pre != 0));
}

wp_bool rp_glyphrun_needed(const u8 *utf8, u32 len)
{
    u32 pos = 0;

    while (pos < len) {
        u32 cp;
        u32 n = utf8_decode(utf8 + pos, len - pos, &cp);
        if (n == 0) { pos++; continue; }
        if (rp_gk_find(cp) != NULL) return WP_TRUE;
        pos += n;
    }
    return WP_FALSE;
}

i32 rp_glyphrun_text(plat_gc *gc, const rp_glyphrun_face *face, i32 x, i32 y,
                     const u8 *utf8, u32 len, u8 r, u8 g, u8 b)
{
    char seg[128];
    u32 seg_n = 0, pos = 0;
    i32 x0 = x, gy;
    rp_gk_geom gm;
    wp_bool draw = (wp_bool)(gc != NULL);
    wp_bool bold = (wp_bool)((face->style & PLAT_STYLE_BOLD) != 0);
    wp_bool under = (wp_bool)((face->style & PLAT_STYLE_UNDERLINE) != 0);
    wp_bool italic = (wp_bool)((face->style & PLAT_STYLE_ITALIC) != 0);

    if (face->cap > 0) rp_gk_cap_geometry(face->cap, &gm);
    else rp_gk_screen_geometry(face->cellh, &gm);
    gy = y + face->glyph_dy;
    gm.thin = face->thin;
    gm.prop = face->prop;

#define GR_FLUSH() do { \
        if (seg_n > 0) { \
            x += face->text(face->ctx, seg, seg_n, x, y, draw); \
            seg_n = 0; \
        } \
    } while (0)

    while (pos < len) {
        u32 cp;
        u32 n = utf8_decode(utf8 + pos, len - pos, &cp);
        const rp_gk_char *e;

        if (n == 0) { cp = '?'; n = 1; }
        e = rp_gk_find(cp);
        if (!drawn_by_glyph(e)) {
            if (seg_n + 1 >= sizeof(seg)) GR_FLUSH();
            seg[seg_n++] = (char)face_byte(face, cp, e);
        } else {
            i32 w, cx;
            GR_FLUSH();
            if (e->pre != 0) {
                i32 pw = rp_gk_advance_px(&gm, (u8)(e->pre - 1));
                if (draw) rp_gk_draw(gc, (u8)(e->pre - 1), &gm, italic, x, gy, r, g, b);
                if (draw && under) (void)plat_fill_rect(gc, x, gy + gm.px, pw, gm.px, r, g, b);
                x += pw;
            }
            cx = x;
            if (e->glyph != 0) {
                w = rp_gk_advance_px(&gm, (u8)(e->glyph - 1)) + (bold ? gm.bold : 0);
                if (draw) {
                    rp_gk_draw(gc, (u8)(e->glyph - 1), &gm, italic, x, gy, r, g, b);
                    if (bold) rp_gk_draw(gc, (u8)(e->glyph - 1), &gm, italic, x + gm.bold, gy, r, g, b);
                    if (under) (void)plat_fill_rect(gc, x, gy + gm.px, w, gm.px, r, g, b);
                }
            } else {
                char one = (char)face_byte(face, e->base, NULL);
                w = face->text(face->ctx, &one, 1, x, y, draw);
            }
            if (e->over != 0 && draw) {
                i32 ox = cx + (w - gm.w8) / 2;
                rp_gk_draw(gc, (u8)(e->over - 1), &gm, italic, ox, gy, r, g, b);
                if (bold) rp_gk_draw(gc, (u8)(e->over - 1), &gm, italic, ox + gm.bold, gy, r, g, b);
            }
            x = cx + w;
        }
        pos += n;
    }
    GR_FLUSH();
#undef GR_FLUSH
    return x - x0;
}
