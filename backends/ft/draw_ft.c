/* SPDX-License-Identifier: LGPL-2.1-or-later */
#include <stdlib.h>
#include <string.h>
#include <ft2build.h>
#include FT_FREETYPE_H
#include FT_OUTLINE_H
#include FT_STROKER_H
#include "platform.h"
#include "utf8.h"
#include "ft_internal.h"

/* Drawing into a buffer of 32-bit pixels (ft_internal.h). Everything is
   clipped to the buffer. Shapes go through FreeType's own rasteriser, so
   their edges are as smooth as the letters'. */

/* ---- The code page --------------------------------------------------------
   Text is UTF-8 here from end to end. The 8-bit page the seam asks about
   is ISO-8859-1, as on X11 and the Amiga: what an old file's bytes mean
   when they are not UTF-8. */
wp_status plat_utf8_to_native(const u8 *utf8, u32 len, u8 *out, u32 out_cap, u32 *out_len, u32 *unmapped_count)
{
    u32 pos = 0, written = 0, unmapped = 0;

    if (utf8 == NULL || out == NULL) return WP_ERR;
    while (pos < len && written < out_cap) {
        u32 cp, n = utf8_decode(utf8 + pos, len - pos, &cp);

        if (n == 0) { out[written++] = '?'; unmapped++; pos++; continue; }
        if (cp <= 0xFF) {
            out[written++] = (u8)cp;
        } else {
            u8 f = utf8_ascii_fallback(cp);
            out[written++] = f != 0 ? f : (u8)'?';
            if (f == 0) unmapped++;
        }
        pos += n;
    }
    if (out_len) *out_len = written;
    if (unmapped_count) *unmapped_count = unmapped;
    return WP_OK;
}

wp_status plat_native_to_utf8(const u8 *native, u32 len, u8 *out, u32 out_cap, u32 *out_len)
{
    u32 i, j, written = 0;

    if (native == NULL || out == NULL) return WP_ERR;
    for (i = 0; i < len; i++) {
        u8 tmp[4];
        u32 n = utf8_encode((u32)native[i], tmp);
        if (written + n > out_cap) break;
        for (j = 0; j < n; j++) out[written++] = tmp[j];
    }
    if (out_len) *out_len = written;
    return WP_OK;
}

/* ---- Pixels -------------------------------------------------------------- */

#define FT_RGB(r, g, b) ((ft_pixel)(0xFF000000u | ((ft_pixel)(r) << 16) | ((ft_pixel)(g) << 8) | (ft_pixel)(b)))

/* Fails to compile where an int is not 32 bits. */
typedef char ft_pixel_is_32_bits[sizeof(ft_pixel) == 4 ? 1 : -1];

static ft_pixel mix(ft_pixel under, ft_pixel over, u32 a)
{
    u32 na = 255u - a;
    u32 r = (((under >> 16) & 255u) * na + ((over >> 16) & 255u) * a + 127u) / 255u;
    u32 g = (((under >> 8) & 255u) * na + ((over >> 8) & 255u) * a + 127u) / 255u;
    u32 b = ((under & 255u) * na + (over & 255u) * a + 127u) / 255u;
    return FT_RGB(r, g, b);
}

static wp_bool clip(const ft_gc *gc, i32 *x, i32 *y, i32 *w, i32 *h)
{
    if (*x < 0) { *w += *x; *x = 0; }
    if (*y < 0) { *h += *y; *y = 0; }
    if (*w > gc->w - *x) *w = gc->w - *x;
    if (*h > gc->h - *y) *h = gc->h - *y;
    return (wp_bool)(*w > 0 && *h > 0);
}

static void fill(ft_gc *gc, i32 x, i32 y, i32 w, i32 h, ft_pixel colour)
{
    i32 i, j;

    if (!clip(gc, &x, &y, &w, &h)) return;
    for (j = 0; j < h; j++) {
        ft_pixel *p = gc->px + (long)(y + j) * gc->stride + x;
        for (i = 0; i < w; i++) p[i] = colour;
    }
}

void ft_invert_rect(ft_gc *gc, i32 x, i32 y, i32 w, i32 h)
{
    i32 i, j;

    if (!clip(gc, &x, &y, &w, &h)) return;
    for (j = 0; j < h; j++) {
        ft_pixel *p = gc->px + (long)(y + j) * gc->stride + x;
        for (i = 0; i < w; i++) p[i] ^= 0x00FFFFFFu;
    }
}

wp_status plat_fill_rect(plat_gc *gc, i32 x, i32 y, i32 w, i32 h, u8 r, u8 g, u8 b)
{
    if (gc == NULL) return WP_ERR;
    fill((ft_gc *)gc, x, y, w, h, FT_RGB(r, g, b));
    return WP_OK;
}

wp_status plat_fill_shade(plat_gc *gc, i32 x, i32 y, i32 w, i32 h, u8 percent)
{
    u32 v = 255u - ((u32)(percent > 100 ? 100 : percent) * 255u) / 100u;

    if (gc == NULL) return WP_ERR;
    if (percent > 0) fill((ft_gc *)gc, x, y, w, h, FT_RGB(v, v, v));
    return WP_OK;
}

/* ---- Text ---------------------------------------------------------------- */

/* `pen` is in 64ths of a pixel. Answers the letter's advance, in them. */
static i32 put_letter(ft_gc *gc, const ft_font *f, u32 cp, long pen, i32 base, ft_pixel colour)
{
    ft_glyph g;
    i32 i, j, x;

    pen += 8;   /* to the nearest quarter */
    x = (i32)(pen >= 0 ? pen / 64 : -((63 - pen) / 64));
    ft_letter(f, cp, (int)((pen - (long)x * 64) / 16), &g);
    if (g.bits != NULL) {
        i32 left = x + g.left, top = base - g.top;
        for (j = 0; j < g.h; j++) {
            ft_pixel *row;
            if (top + j < 0 || top + j >= gc->h) continue;
            row = gc->px + (long)(top + j) * gc->stride;
            for (i = 0; i < g.w; i++) {
                u8 a = g.bits[j * g.w + i];
                if (a != 0 && left + i >= 0 && left + i < gc->w) row[left + i] = mix(row[left + i], colour, a);
            }
        }
    }
    return g.advance;
}

wp_status plat_draw_text(plat_gc *gc, plat_font *font, i32 x, i32 y, const u8 *utf8, u32 len, u8 r, u8 g, u8 b)
{
    static const int dx[4] = { -1, 1, 0, 0 }, dy[4] = { 0, 0, -1, 1 };
    ft_gc *fg = (ft_gc *)gc;
    const ft_font *f = (const ft_font *)font;
    ft_pixel colour = FT_RGB(r, g, b);
    u32 pos = 0;
    long pen = (long)x * 64;
    i32 k, px, wide;

    if (fg == NULL || f == NULL || utf8 == NULL) return WP_ERR;
    while (pos < len) {
        u32 cp, n = utf8_decode(utf8 + pos, len - pos, &cp);

        if (n == 0) { n = 1; cp = 0xFFFDu; }
        if (f->style & PLAT_STYLE_OUTLINE) {
            /* Hollow: the ink a pixel each way, white over the middle. */
            for (k = 0; k < 4; k++) (void)put_letter(fg, f, cp, pen + dx[k] * 64, y + dy[k], colour);
            pen += put_letter(fg, f, cp, pen, y, FT_RGB(255, 255, 255)) + 64;
        } else {
            pen += put_letter(fg, f, cp, pen, y, colour);
        }
        pos += n;
    }
    px = f->size / 64;
    k = px >= 20 ? px / 14 : 1;
    wide = (i32)((pen + 32) / 64) - x;
    if (f->style & PLAT_STYLE_UNDERLINE) fill(fg, x, y + 1 + k / 2, wide, k, colour);
    if (f->style & PLAT_STYLE_STRIKE) fill(fg, x, y - px * 3 / 10, wide, k, colour);
    return WP_OK;
}

/* ---- Shapes ---------------------------------------------------------------- */

typedef struct { ft_gc *gc; ft_pixel colour; } span_to;

static void spans(int y, int count, const FT_Span *sp, void *user)
{
    span_to *t = (span_to *)user;
    i32 row = -1 - (i32)y;   /* FreeType's rows go up from 0 */
    ft_pixel *p;

    if (row < 0 || row >= t->gc->h) return;
    p = t->gc->px + (long)row * t->gc->stride;
    while (count-- > 0) {
        i32 x = sp->x, end = x + (i32)sp->len;
        if (x < 0) x = 0;
        if (end > t->gc->w) end = t->gc->w;
        for (; x < end; x++) p[x] = mix(p[x], t->colour, sp->coverage);
        sp++;
    }
}

static wp_status render(ft_gc *gc, FT_Outline *o, u8 r, u8 g, u8 b)
{
    FT_Raster_Params params;
    span_to t;

    t.gc = gc;
    t.colour = FT_RGB(r, g, b);
    memset(&params, 0, sizeof params);
    params.flags = FT_RASTER_FLAG_AA | FT_RASTER_FLAG_DIRECT | FT_RASTER_FLAG_CLIP;
    params.gray_spans = spans;
    params.user = &t;
    params.clip_box.xMax = gc->w;
    params.clip_box.yMin = -gc->h;
    return FT_Outline_Render((FT_Library)ft_library(), o, &params) == 0 ? WP_OK : WP_ERR;
}

/* FreeType counts an outline's points in 16 bits, signed until 2.13.3. */
#define FT_MAX_POINTS 16000u

static wp_bool new_outline(const i32 *xy, u16 n, i32 half, FT_Outline *o)
{
    u16 i;

    if (n > FT_MAX_POINTS || ft_library() == NULL ||
        FT_Outline_New((FT_Library)ft_library(), n, 1, o) != 0) return WP_FALSE;
    for (i = 0; i < n; i++) {
        o->points[i].x = (FT_Pos)xy[i * 2] * 64 + half;
        o->points[i].y = -((FT_Pos)xy[i * 2 + 1] * 64 + half);
        o->tags[i] = FT_CURVE_TAG_ON;
    }
    o->contours[0] = (short)(n - 1);
    return WP_TRUE;
}

wp_status plat_fill_polygon(plat_gc *gc, const i32 *xy, u16 n, u8 r, u8 g, u8 b)
{
    FT_Outline o;
    wp_status st;

    if (gc == NULL) return WP_ERR;
    if (n < 3) return WP_OK;
    if (!new_outline(xy, n, 0, &o)) return plat_polygon_by_spans(gc, xy, n, r, g, b, 0);
    o.flags |= FT_OUTLINE_EVEN_ODD_FILL;
    st = render((ft_gc *)gc, &o, r, g, b);
    (void)FT_Outline_Done((FT_Library)ft_library(), &o);
    return st;
}

/* The line's outline, round at the joints and ends, centred on the
   middle of the pixels it runs through. */
wp_status plat_draw_polyline(plat_gc *gc, const i32 *xy, u16 n, i32 width, u8 r, u8 g, u8 b)
{
    FT_Library lib = (FT_Library)ft_library();
    FT_Outline path, line;
    FT_Stroker stroker;
    FT_UInt points = 0, contours = 0;
    wp_status st = WP_ERR;

    if (gc == NULL) return WP_ERR;
    if (n < 2) return WP_OK;
    if (width < 1) width = 1;
    if (!new_outline(xy, n, 32, &path)) return plat_polyline_by_polygons(gc, xy, n, width, r, g, b);
    if (FT_Stroker_New(lib, &stroker) == 0) {
        FT_Stroker_Set(stroker, (FT_Fixed)width * 32, FT_STROKER_LINECAP_ROUND, FT_STROKER_LINEJOIN_ROUND, 0);
        if (FT_Stroker_ParseOutline(stroker, &path, 1) == 0 &&
            FT_Stroker_GetCounts(stroker, &points, &contours) == 0 && points < 32000u &&
            FT_Outline_New(lib, points, (FT_Int)contours, &line) == 0) {
            line.n_points = 0;
            line.n_contours = 0;
            FT_Stroker_Export(stroker, &line);
            st = render((ft_gc *)gc, &line, r, g, b);
            (void)FT_Outline_Done(lib, &line);
        }
        FT_Stroker_Done(stroker);
    }
    (void)FT_Outline_Done(lib, &path);
    return st == WP_OK ? st : plat_polyline_by_polygons(gc, xy, n, width, r, g, b);
}

/* ---- Bitmaps --------------------------------------------------------------- */

wp_status plat_draw_mono(plat_gc *gc, i32 x, i32 y, i32 w, i32 h,
                         const u16 *rows, u32 row_words, u8 r, u8 g, u8 b)
{
    if (gc == NULL || rows == NULL || row_words == 0) return WP_ERR;
    return plat_mono_by_runs(gc, x, y, w, h, rows, row_words, r, g, b);
}

wp_status plat_draw_image(plat_gc *gc, i32 x, i32 y, i32 w, i32 h,
                           const u8 *pixels, i32 src_width_px, i32 src_height_px,
                           const u8 palette[][3], u8 palette_count)
{
    ft_gc *fg = (ft_gc *)gc;
    long src_row = ((long)src_width_px + 1) / 2;
    i32 i, j;

    if (fg == NULL || pixels == NULL) return WP_ERR;
    if (w <= 0 || h <= 0 || src_width_px <= 0 || src_height_px <= 0) return WP_ERR;
    if (palette_count < 1 || palette_count > 16) return WP_ERR;
    for (j = 0; j < h; j++) {
        const u8 *src = pixels + ((long)j * src_height_px / h) * src_row;
        ft_pixel *p;

        if (y + j < 0 || y + j >= fg->h) continue;
        p = fg->px + (long)(y + j) * fg->stride;
        for (i = 0; i < w; i++) {
            long sx = (long)i * src_width_px / w;
            u8 v = (u8)((sx & 1) ? (src[sx / 2] & 15) : (src[sx / 2] >> 4));

            if (x + i < 0 || x + i >= fg->w) continue;
            if (v >= palette_count) v = 0;
            p[x + i] = FT_RGB(palette[v][0], palette[v][1], palette[v][2]);
        }
    }
    return WP_OK;
}

/* The buffer is the application's to show. */
void plat_gc_flush(plat_gc *gc) { WP_UNUSED(gc); }
