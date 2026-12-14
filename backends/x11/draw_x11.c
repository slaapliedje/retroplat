/* SPDX-License-Identifier: LGPL-2.1-or-later */
#include <string.h>
#include <X11/Xlib.h>
#include <X11/Xutil.h>
#include "platform.h"
#include "utf8.h"
#include "glyphrun.h"
#include "x11_internal.h"

/* Drawing through Xlib into whatever the shell's x11_gc names
   (x11_internal.h). Coordinates are pixels; y is the top of a line of
   text, as on every backend here, and the font's ascent puts it on its
   baseline. */

/* ---- The code page: ISO-8859-1, the core fonts' -------------------------
   As on the Amiga: 0x80-0xFF are the same bytes; anything above, the
   nearest plain letter, or '?'. */
wp_status plat_utf8_to_native(const u8 *utf8, u32 len,
                               u8 *out, u32 out_cap, u32 *out_len,
                               u32 *unmapped_count)
{
    u32 pos = 0, written = 0, unmapped = 0;

    if (utf8 == NULL || out == NULL) return WP_ERR;
    while (pos < len && written < out_cap) {
        u32 cp;
        u32 n = utf8_decode(utf8 + pos, len - pos, &cp);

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

wp_status plat_native_to_utf8(const u8 *native, u32 len,
                               u8 *out, u32 out_cap, u32 *out_len)
{
    u32 i, written = 0;

    if (native == NULL || out == NULL) return WP_ERR;
    for (i = 0; i < len; i++) {
        u8 tmp[4];
        u32 n = utf8_encode((u32)native[i], tmp), j;
        if (written + n > out_cap) break;
        for (j = 0; j < n; j++) out[written++] = tmp[j];
    }
    if (out_len) *out_len = written;
    return WP_OK;
}

/* ---- Colours ------------------------------------------------------------
   A monochrome screen has black and white, split at the same brightness
   the ST and the Mac use. A colour one allocates each colour once, read
   only and shared, and keeps it: a word processor uses a handful. A
   colormap that is full answers the nearer of black and white. */
#define X11_COLOURS 64
static struct { u8 r, g, b; unsigned long px; Colormap cmap; } g_col[X11_COLOURS];
static u32 g_ncol = 0;

unsigned long x11_pixel(x11_gc *gc, u8 r, u8 g, u8 b)
{
    int scr = DefaultScreen(gc->dpy);
    wp_bool light = (wp_bool)((u32)r + (u32)g + (u32)b >= 384u);
    XColor c;
    u32 i;

    if (gc->depth <= 1)
        return light ? WhitePixel(gc->dpy, scr) : BlackPixel(gc->dpy, scr);
    for (i = 0; i < g_ncol; i++)
        if (g_col[i].r == r && g_col[i].g == g && g_col[i].b == b && g_col[i].cmap == gc->cmap)
            return g_col[i].px;
    c.red = (unsigned short)(r * 257u);
    c.green = (unsigned short)(g * 257u);
    c.blue = (unsigned short)(b * 257u);
    c.flags = DoRed | DoGreen | DoBlue;
    if (!XAllocColor(gc->dpy, gc->cmap, &c))
        return light ? WhitePixel(gc->dpy, scr) : BlackPixel(gc->dpy, scr);
    if (g_ncol < X11_COLOURS) {
        g_col[g_ncol].r = r; g_col[g_ncol].g = g; g_col[g_ncol].b = b;
        g_col[g_ncol].px = c.pixel; g_col[g_ncol].cmap = gc->cmap;
        g_ncol++;
    }
    return c.pixel;
}

static void solid(x11_gc *gc, u8 r, u8 g, u8 b)
{
    XSetFillStyle(gc->dpy, gc->gc, FillSolid);
    XSetForeground(gc->dpy, gc->gc, x11_pixel(gc, r, g, b));
}

/* ---- Text ------------------------------------------------------------- */

static void line_under(x11_gc *gc, const x11_font *xf, i32 x, i32 base, i32 w)
{
    i32 t = xf->size_px >= 20 ? 2 : 1;
    if (xf->style & PLAT_STYLE_UNDERLINE)
        XFillRectangle(gc->dpy, gc->d, gc->gc, (int)x, (int)(base + 1 + t / 2), (unsigned)w, (unsigned)t);
    if (xf->style & PLAT_STYLE_STRIKE)
        XFillRectangle(gc->dpy, gc->d, gc->gc, (int)x,
                       (int)(base - (xf->fs != NULL ? xf->fs->ascent : xf->size_px) / 3), (unsigned)w, (unsigned)t);
}

/* Hollow letters (PLAT_STYLE_OUTLINE), which X has no style for: each
   letter in the ink a pixel each way, then in white over the middle,
   each a pixel further on than the font's own advance, as metrics_x11.c
   measures it. The width drawn. */
static i32 outline_text(x11_gc *xg, const x11_font *xf, i32 x, i32 base, const char *s, u32 n)
{
    static const int dx[4] = { -1, 1, 0, 0 }, dy[4] = { 0, 0, -1, 1 };
    i32 cx;
    u32 i;
    int k;

    for (k = 0; k < 5; k++) {
        if (k == 4) XSetForeground(xg->dpy, xg->gc, x11_pixel(xg, 255, 255, 255));
        for (i = 0, cx = x; i < n; i++) {
            if (k < 4) XDrawString(xg->dpy, xg->d, xg->gc, (int)cx + dx[k], (int)base + dy[k], s + i, 1);
            else XDrawString(xg->dpy, xg->d, xg->gc, (int)cx, (int)base, s + i, 1);
            cx += (i32)XTextWidth(xf->fs, s + i, 1) + 1;
        }
    }
    return cx - x;
}

typedef struct { x11_gc *gc; const x11_font *xf; } x11_gr_ctx;

static i32 x11_gr_text(void *ctx, const char *bytes, u32 n, i32 x, i32 y, wp_bool draw)
{
    x11_gr_ctx *c = (x11_gr_ctx *)ctx;
    if (draw && c->gc != NULL) {
        XDrawString(c->gc->dpy, c->gc->d, c->gc->gc, (int)x, (int)y, bytes, (int)n);
        if (c->xf->synth_bold)
            XDrawString(c->gc->dpy, c->gc->d, c->gc->gc, (int)x + 1, (int)y, bytes, (int)n);
    }
    return (i32)XTextWidth(c->xf->fs, bytes, (int)n) + (c->xf->synth_bold ? 1 : 0);
}

static u8 x11_gr_native(void *ctx, u32 cp)
{
    (void)ctx;
    return (cp >= 0x20 && cp <= 0xFF && cp != 0x7F && !(cp >= 0x80 && cp < 0xA0)) ? (u8)cp : 0;
}

/* How high the font's byte inks: its own drawing's ascent, not the
   font's, which is its tallest letter's (and an accent's room). */
static i32 x11_gr_ink_above(void *ctx, u8 byte)
{
    x11_gr_ctx *c = (x11_gr_ctx *)ctx;
    char one = (char)byte;
    int dir, asc, desc;
    XCharStruct ov;

    XTextExtents(c->xf->fs, &one, 1, &dir, &asc, &desc, &ov);
    return (i32)ov.ascent;
}

static void x11_face(const x11_font *xf, x11_gr_ctx *c, rp_glyphrun_face *face)
{
    face->text = x11_gr_text;
    face->native = x11_gr_native;
    face->ink_above = x11_gr_ink_above;
    face->ctx = c;
    face->cellh = (i32)xf->fs->ascent + (i32)xf->fs->descent;
    /* An X face has room above its capitals, as a Mac one has: sized by
       them, not the cell. A capital is about three quarters of the ascent. */
    face->cap = ((i32)xf->fs->ascent * 3 + 2) / 4;
    /* A character's ink is its ascent's rows ABOVE the pen's row, as
       QuickDraw's is: on it (0), retroplat's letters stood a pixel
       below the font's own (T28.4, measured). */
    face->glyph_dy = -1;
    face->thin = WP_TRUE;        /* Adobe's and Bitstream's bitmap faces have hairline strokes */
    face->prop = xf->prop;
    face->tall_px = WP_FALSE;    /* square pixels */
    face->style = (u32)(xf->style & (PLAT_STYLE_BOLD | PLAT_STYLE_ITALIC | PLAT_STYLE_UNDERLINE));
}

void x11_wide_extent(const x11_font *xf, i32 *above, i32 *below)
{
    rp_glyphrun_face face;
    x11_gr_ctx c;

    c.gc = NULL;
    c.xf = xf;
    x11_face(xf, &c, &face);
    rp_glyphrun_wide_extent(&face, above, below);
}

i32 x11_glyphrun(plat_gc *gc, const x11_font *xf, i32 x, i32 y,
                 const u8 *utf8, u32 len, u8 r, u8 g, u8 b)
{
    rp_glyphrun_face face;
    x11_gr_ctx c;

    c.gc = (x11_gc *)gc;
    c.xf = xf;
    x11_face(xf, &c, &face);
    return rp_glyphrun_text(gc, &face, x, y, utf8, len, r, g, b);
}

wp_status plat_draw_text(plat_gc *gc, plat_font *f, i32 x, i32 y,
                          const u8 *utf8, u32 len, u8 r, u8 g, u8 b)
{
    x11_gc *xg = (x11_gc *)gc;
    x11_font *xf = (x11_font *)f;
    char buf[256];
    u32 n, out_len, unmapped;
    i32 base, w;
    wp_status st;

    if (xg == NULL || xf == NULL || utf8 == NULL) return WP_ERR;
    if (xf->fs == NULL) return WP_OK;
    n = (len < (u32)sizeof(buf)) ? len : (u32)sizeof(buf);
    base = y;   /* y is the baseline (platform.h), as QuickDraw's MoveTo */
    solid(xg, r, g, b);
    XSetFont(xg->dpy, xg->gc, xf->fs->fid);
    if (rp_glyphrun_needed(utf8, n)) {
        w = x11_glyphrun(gc, xf, x, base, utf8, n, r, g, b);
        solid(xg, r, g, b);     /* the glyphs may have left a stipple or another colour */
        XSetFont(xg->dpy, xg->gc, xf->fs->fid);
    } else {
        st = plat_utf8_to_native(utf8, n, (u8 *)buf, (u32)sizeof(buf), &out_len, &unmapped);
        if (st != WP_OK) return st;
        if (xf->style & PLAT_STYLE_OUTLINE) {
            w = outline_text(xg, xf, x, base, buf, out_len);
            solid(xg, r, g, b);
        } else {
            XDrawString(xg->dpy, xg->d, xg->gc, (int)x, (int)base, buf, (int)out_len);
            if (xf->synth_bold) XDrawString(xg->dpy, xg->d, xg->gc, (int)x + 1, (int)base, buf, (int)out_len);
            w = (i32)XTextWidth(xf->fs, buf, (int)out_len) + (xf->synth_bold ? 1 : 0);
        }
    }
    if (xf->style & (PLAT_STYLE_UNDERLINE | PLAT_STYLE_STRIKE)) line_under(xg, xf, x, base, w);
    return WP_OK;
}

/* ---- Fills ------------------------------------------------------------ */

wp_status plat_fill_rect(plat_gc *gc, i32 x, i32 y, i32 w, i32 h,
                          u8 r, u8 g, u8 b)
{
    x11_gc *xg = (x11_gc *)gc;
    if (xg == NULL) return WP_ERR;
    if (w <= 0 || h <= 0) return WP_OK;
    solid(xg, r, g, b);
    XFillRectangle(xg->dpy, xg->d, xg->gc, (int)x, (int)y, (unsigned)w, (unsigned)h);
    return WP_OK;
}

/* A grey on a monochrome screen is a stipple, black over what is there,
   as the ST's and the Mac's patterns are; on a colour one, the grey
   itself. Four steps, the Mac's. */
static const unsigned char g_stip[3][8] = {
    { 0x88, 0x00, 0x22, 0x00, 0x88, 0x00, 0x22, 0x00 },   /* light */
    { 0xAA, 0x55, 0xAA, 0x55, 0xAA, 0x55, 0xAA, 0x55 },   /* half  */
    { 0x77, 0xFF, 0xDD, 0xFF, 0x77, 0xFF, 0xDD, 0xFF }    /* dark  */
};
static Pixmap g_stip_pm[3];
static Display *g_stip_dpy = NULL;

static void grey(x11_gc *gc, u8 percent)
{
    int k;

    if (gc->depth > 1 || percent >= 88) {
        int level = 255 - ((int)(percent > 100 ? 100 : percent) * 255) / 100;
        if (gc->depth <= 1) level = 0;
        solid(gc, (u8)level, (u8)level, (u8)level);
        return;
    }
    if (g_stip_dpy != gc->dpy) {
        for (k = 0; k < 3; k++)
            g_stip_pm[k] = XCreateBitmapFromData(gc->dpy, gc->d, (const char *)g_stip[k], 8, 8);
        g_stip_dpy = gc->dpy;
    }
    k = percent < 38 ? 0 : (percent < 63 ? 1 : 2);
    XSetForeground(gc->dpy, gc->gc, BlackPixel(gc->dpy, DefaultScreen(gc->dpy)));
    XSetStipple(gc->dpy, gc->gc, g_stip_pm[k]);
    XSetFillStyle(gc->dpy, gc->gc, FillStippled);
}

wp_status plat_fill_shade(plat_gc *gc, i32 x, i32 y, i32 w, i32 h, u8 percent)
{
    x11_gc *xg = (x11_gc *)gc;
    if (xg == NULL) return WP_ERR;
    if (w <= 0 || h <= 0 || percent == 0) return WP_OK;
    grey(xg, percent);
    XFillRectangle(xg->dpy, xg->d, xg->gc, (int)x, (int)y, (unsigned)w, (unsigned)h);
    XSetFillStyle(xg->dpy, xg->gc, FillSolid);
    return WP_OK;
}

/* ---- Vectors ---------------------------------------------------------- */

static void vector_colour(x11_gc *gc, u8 r, u8 g, u8 b)
{
    u8 p = gc->depth <= 1 ? plat_luma_percent(r, g, b) : 0;
    if (p == 0) solid(gc, r, g, b);
    else grey(gc, p);
}

#define X11_MAX_POINTS 512

wp_status plat_fill_polygon(plat_gc *gc, const i32 *xy, u16 n, u8 r, u8 g, u8 b)
{
    x11_gc *xg = (x11_gc *)gc;
    XPoint pts[X11_MAX_POINTS];
    u16 i;

    if (xg == NULL) return WP_ERR;
    if (n < 3) return WP_OK;
    if (n > X11_MAX_POINTS) return plat_polygon_by_spans(gc, xy, n, r, g, b, xg->depth <= 1 ? plat_luma_percent(r, g, b) : 0);
    for (i = 0; i < n; i++) { pts[i].x = (short)xy[i * 2]; pts[i].y = (short)xy[i * 2 + 1]; }
    vector_colour(xg, r, g, b);
    XFillPolygon(xg->dpy, xg->d, xg->gc, pts, (int)n, Complex, CoordModeOrigin);
    XSetFillStyle(xg->dpy, xg->gc, FillSolid);
    return WP_OK;
}

wp_status plat_draw_polyline(plat_gc *gc, const i32 *xy, u16 n, i32 width,
                             u8 r, u8 g, u8 b)
{
    x11_gc *xg = (x11_gc *)gc;
    XPoint pts[X11_MAX_POINTS];
    u16 i;

    if (xg == NULL) return WP_ERR;
    if (n < 2) return WP_OK;
    if (n > X11_MAX_POINTS) return plat_polyline_by_polygons(gc, xy, n, width, r, g, b);
    for (i = 0; i < n; i++) { pts[i].x = (short)xy[i * 2]; pts[i].y = (short)xy[i * 2 + 1]; }
    vector_colour(xg, r, g, b);
    /* Round joints and ends, centred on the line, as the other machines draw. */
    XSetLineAttributes(xg->dpy, xg->gc, (unsigned)(width > 1 ? width : 0), LineSolid, CapRound, JoinRound);
    XDrawLines(xg->dpy, xg->d, xg->gc, pts, (int)n, CoordModeOrigin);
    XSetLineAttributes(xg->dpy, xg->gc, 0, LineSolid, CapButt, JoinMiter);
    XSetFillStyle(xg->dpy, xg->gc, FillSolid);
    return WP_OK;
}

/* ---- Bitmaps ------------------------------------------------------------
   An icon: its rows become an X bitmap (bytes, least significant bit the
   leftmost pixel) used as a stipple, so set pixels take the colour and
   clear ones are left alone. */
wp_status plat_draw_mono(plat_gc *gc, i32 x, i32 y, i32 w, i32 h,
                         const u16 *rows, u32 row_words, u8 r, u8 g, u8 b)
{
    x11_gc *xg = (x11_gc *)gc;
    u32 bpr, row, k;
    unsigned char *bits;
    Pixmap pm;

    if (xg == NULL || rows == NULL || row_words == 0) return WP_ERR;
    if (w > (i32)(row_words * 16u)) w = (i32)(row_words * 16u);
    if (w <= 0 || h <= 0) return WP_OK;
    bpr = row_words * 2u;
    bits = (unsigned char *)mem_alloc(bpr * (u32)h);
    if (bits == NULL) return plat_mono_by_runs(gc, x, y, w, h, rows, row_words, r, g, b);
    for (row = 0; row < (u32)h; row++) {
        for (k = 0; k < row_words; k++) {
            u16 v = rows[row * row_words + k];
            u32 bit;
            unsigned char hi = 0, lo = 0;
            for (bit = 0; bit < 8; bit++) {
                if (v & (0x8000u >> bit)) hi |= (unsigned char)(1u << bit);
                if (v & (0x0080u >> bit)) lo |= (unsigned char)(1u << bit);
            }
            bits[row * bpr + k * 2] = hi;
            bits[row * bpr + k * 2 + 1] = lo;
        }
    }
    pm = XCreateBitmapFromData(xg->dpy, xg->d, (const char *)bits, (unsigned)(row_words * 16u), (unsigned)h);
    mem_free(bits);
    XSetForeground(xg->dpy, xg->gc, x11_pixel(xg, r, g, b));
    XSetStipple(xg->dpy, xg->gc, pm);
    XSetTSOrigin(xg->dpy, xg->gc, (int)x, (int)y);
    XSetFillStyle(xg->dpy, xg->gc, FillStippled);
    XFillRectangle(xg->dpy, xg->d, xg->gc, (int)x, (int)y, (unsigned)w, (unsigned)h);
    XSetFillStyle(xg->dpy, xg->gc, FillSolid);
    XSetTSOrigin(xg->dpy, xg->gc, 0, 0);
    XFreePixmap(xg->dpy, pm);
    return WP_OK;
}

/* A picture: 4-bit packed pixels into a palette of up to 16, scaled to
   w x h by nearest pixel. Colour screens take the palette; a monochrome
   one an ordered dither, as on the Mac. */
static const u8 g_bayer4[4][4] = {
    {  0,  8,  2, 10 }, { 12,  4, 14,  6 }, {  3, 11,  1,  9 }, { 15,  7, 13,  5 }
};

wp_status plat_draw_image(plat_gc *gc, i32 x, i32 y, i32 w, i32 h,
                           const u8 *pixels, i32 src_width_px, i32 src_height_px,
                           const u8 palette[][3], u8 palette_count)
{
    x11_gc *xg = (x11_gc *)gc;
    unsigned long px[16];
    XImage *img;
    char *data;
    int scr;
    Visual *vis;
    u32 src_row_bytes;
    i32 dx, dy;
    u8 i;

    if (xg == NULL || pixels == NULL) return WP_ERR;
    if (w <= 0 || h <= 0 || src_width_px <= 0 || src_height_px <= 0) return WP_ERR;
    if (palette_count < 1 || palette_count > 16) return WP_ERR;

    scr = DefaultScreen(xg->dpy);
    vis = DefaultVisual(xg->dpy, scr);
    for (i = 0; i < palette_count; i++)
        px[i] = x11_pixel(xg, palette[i][0], palette[i][1], palette[i][2]);
    if (xg->depth <= 1) {
        data = (char *)mem_alloc((u32)(((w + 7) / 8) * h));
        if (data == NULL) return WP_NOMEM;
        img = XCreateImage(xg->dpy, vis, 1, XYBitmap, 0, data, (unsigned)w, (unsigned)h, 8, 0);
    } else {
        data = (char *)mem_alloc((u32)(w * h * 4));
        if (data == NULL) return WP_NOMEM;
        img = XCreateImage(xg->dpy, vis, (unsigned)xg->depth, ZPixmap, 0, data, (unsigned)w, (unsigned)h, 32, 0);
    }
    if (img == NULL) { mem_free(data); return WP_NOMEM; }

    src_row_bytes = ((u32)src_width_px + 1u) / 2u;
    for (dy = 0; dy < h; dy++) {
        i32 sy = (i32)(((long)dy * src_height_px) / h);
        const u8 *srow = pixels + (u32)sy * src_row_bytes;
        for (dx = 0; dx < w; dx++) {
            i32 sx = (i32)(((long)dx * src_width_px) / w);
            u8 byte = srow[sx / 2];
            u8 nib = (u8)((sx % 2 == 0) ? (byte >> 4) : (byte & 0x0F));
            if (nib >= palette_count) nib = 0;
            if (xg->depth <= 1) {
                u32 lum = ((u32)palette[nib][0] + palette[nib][1] + palette[nib][2]) / 3u;
                u32 thr = (u32)g_bayer4[dy & 3][dx & 3] * 16u + 8u;
                XPutPixel(img, dx, dy, lum <= thr ? 1UL : 0UL);   /* XYBitmap: 1 is the GC's foreground */
            } else {
                XPutPixel(img, dx, dy, px[nib]);
            }
        }
    }
    if (xg->depth <= 1) {
        XSetForeground(xg->dpy, xg->gc, BlackPixel(xg->dpy, scr));
        XSetBackground(xg->dpy, xg->gc, WhitePixel(xg->dpy, scr));
    }
    XSetFillStyle(xg->dpy, xg->gc, FillSolid);
    XPutImage(xg->dpy, xg->d, xg->gc, img, 0, 0, (int)x, (int)y, (unsigned)w, (unsigned)h);
    img->data = NULL;     /* ours, from mem_alloc: XDestroyImage would free() it */
    XDestroyImage(img);
    mem_free(data);
    return WP_OK;
}

/* Xlib buffers requests; the shell flushes when it is done drawing. */
void plat_gc_flush(plat_gc *gc)
{
    x11_gc *xg = (x11_gc *)gc;
    if (xg != NULL && xg->dpy != NULL) XFlush(xg->dpy);
}
