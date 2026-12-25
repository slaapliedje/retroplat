/* SPDX-License-Identifier: LGPL-2.1-or-later */
#include <stdio.h>
#include <string.h>
#include "platform.h"
#include "ft_internal.h"

/* backends/ft, run: what it measures and what it draws, on this machine's
   own fonts, so nothing here depends on which they are. */

#define W 400
#define H 120
static ft_pixel g_px[H][W + 3];   /* a stride wider than the picture */
static ft_gc g_gc;
static int g_bad = 0;

static void check(int ok, const char *what)
{
    if (!ok) { printf("FAIL ft: %s\n", what); g_bad++; }
}

static void clear(void)
{
    int x, y;
    for (y = 0; y < H; y++) for (x = 0; x < W + 3; x++) g_px[y][x] = 0xFFFFFFFFu;
}

/* The first and last column with ink in it; 0 when there is none. */
static int ink(int *left, int *right)
{
    int x, y, any = 0;
    *left = W;
    *right = -1;
    for (y = 0; y < H; y++)
        for (x = 0; x < W + 3; x++)
            if (g_px[y][x] != 0xFFFFFFFFu) {
                any = 1;
                if (x < *left) *left = x;
                if (x > *right) *right = x;
            }
    return any;
}

static i32 width_px(plat_font *f, const char *s)
{
    i32 tw = 0;
    (void)plat_measure_text(f, (const u8 *)s, (u32)strlen(s), &tw);
    return ft_twips_to_px(tw);
}

int main(void)
{
    static const i32 square[8] = { 10, 10, 30, 10, 30, 30, 10, 30 };
    static const i32 across[4] = { 10, 50, 60, 50 };
    static const u8 pic[2] = { 0x01, 0x10 };
    static const u8 pal[2][3] = { { 255, 0, 0 }, { 0, 0, 255 } };
    static const u16 icon[2] = { 0x8000u, 0x0001u };
    plat_gc *gc = (plat_gc *)&g_gc;
    plat_font *f, *bold, *mono;
    plat_font_metrics m;
    i32 n, w, half, all, dpi;
    int l, r;

    g_gc.px = &g_px[0][0];
    g_gc.w = W;
    g_gc.h = H;
    g_gc.stride = W + 3;

    for (dpi = 96; dpi <= 240; dpi += 24) {
        ft_set_dpi(dpi);
        for (n = 0; n < 5000; n++)
            if (ft_twips_to_px(ft_px_to_twips(n)) != n) break;
        check(n == 5000, "pixels to twips and back");
    }
    ft_set_dpi(96);

    check(plat_font_open((const u8 *)"Times", 5, 480, 0, &f) == WP_OK, "a font opens");
    check(plat_font_open((const u8 *)"Times", 5, 480, PLAT_STYLE_BOLD | PLAT_STYLE_UNDERLINE, &bold) == WP_OK, "a bold one");
    check(plat_font_open((const u8 *)"", 0, 240, 0, &mono) == WP_OK, "the fixed-pitch one");
    memset(&m, 0, sizeof m);
    check(plat_font_metrics_get(f, &m) == WP_OK && m.ascent > 240 && m.ascent < 960 && m.descent > 0, "its metrics");
    check(width_px(mono, "iiiiiiiiii") == width_px(mono, "MMMMMMMMMM"), "no name is a fixed pitch");
    check(width_px(f, "iiiiiiiiii") < width_px(f, "MMMMMMMMMM"), "Times is not");

    /* Parts add up to the whole, near enough that a caret stands right. */
    all = width_px(f, "Adventurer's record");
    half = width_px(f, "Adventurer's") + width_px(f, " record");
    check(all - half <= 1 && half - all <= 1, "a line is the sum of its words");

    clear();
    w = width_px(f, "Harm");
    check(plat_draw_text(gc, f, 20, 60, (const u8 *)"Harm", 4, 0, 0, 0) == WP_OK && ink(&l, &r), "text is drawn");
    check(l >= 18 && l <= 26 && r <= 20 + w + 2 && r >= 20 + w - 6, "where and as wide as measured");
    clear();
    (void)plat_draw_text(gc, bold, 20, 60, (const u8 *)" ", 1, 0, 0, 0);
    check(ink(&l, &r), "a space is underlined");

    /* Greek, Cyrillic: from another font if this one has none. */
    clear();
    (void)plat_draw_text(gc, f, 20, 60, (const u8 *)"\xCE\xA9\xD0\x96", 4, 0, 0, 0);
    check(ink(&l, &r) && r > 30, "Greek and Cyrillic");

    /* Off every edge: no write outside (run under a sanitizer, a crash). */
    clear();
    (void)plat_draw_text(gc, f, -30, 5, (const u8 *)"Harmony", 7, 0, 0, 0);
    (void)plat_draw_text(gc, f, W - 10, H + 5, (const u8 *)"Harmony", 7, 0, 0, 0);
    (void)plat_fill_rect(gc, -50, -50, 1000, 1000, 9, 9, 9);
    ft_invert_rect(&g_gc, -5, -5, 2000, 2000);
    check(g_px[0][W] == 0xFFFFFFFFu && g_px[H - 1][W + 2] == 0xFFFFFFFFu, "nothing past the right edge");
    check(g_px[0][0] == 0xFFF6F6F6u && g_px[H - 1][W - 1] == 0xFFF6F6F6u, "inverted");

    clear();
    check(plat_fill_polygon(gc, square, 4, 0, 128, 0) == WP_OK, "a polygon");
    check(g_px[10][10] == 0xFF008000u && g_px[29][29] == 0xFF008000u && g_px[30][30] == 0xFFFFFFFFu &&
          g_px[9][10] == 0xFFFFFFFFu, "covers its own pixels and no others");
    check(plat_draw_polyline(gc, across, 2, 1, 0, 0, 0) == WP_OK && g_px[50][35] == 0xFF000000u &&
          g_px[49][35] == 0xFFFFFFFFu && g_px[51][35] == 0xFFFFFFFFu, "a line one pixel wide is that");

    clear();
    check(plat_draw_image(gc, 40, 40, 4, 4, pic, 2, 2, pal, 2) == WP_OK && g_px[40][40] == 0xFFFF0000u &&
          g_px[40][43] == 0xFF0000FFu && g_px[43][40] == 0xFF0000FFu && g_px[43][43] == 0xFFFF0000u, "a picture, scaled");
    check(plat_draw_mono(gc, 60, 60, 16, 2, icon, 1, 0, 0, 0) == WP_OK && g_px[60][60] == 0xFF000000u &&
          g_px[61][75] == 0xFF000000u && g_px[60][61] == 0xFFFFFFFFu, "an icon");

    plat_font_close(f);
    plat_font_close(bold);
    plat_font_close(mono);
    ft_shutdown();
    if (g_bad == 0) printf("ft: measuring and drawing\n");
    return g_bad != 0;
}
