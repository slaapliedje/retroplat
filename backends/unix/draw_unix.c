/* SPDX-License-Identifier: LGPL-2.1-or-later */
#include <stddef.h>
#include "platform.h"
#include "utf8.h"
#include "tcell_unix.h"

/* Drawing on a Unix terminal: the text-cell screen (tcell_unix.c), drawn
   as DOS draws its own (draw_dos.c) -- one cell per character, two for a
   wide one, the PC's colours -- but in Unicode, which the terminal shows
   as far as it can.

   plat_utf8_to_native and plat_native_to_utf8 are the terminal's
   character set: UTF-8 as it is where the terminal takes it, else
   Latin-1, what SVR4 calls 8-bit text. */

wp_status plat_utf8_to_native(const u8 *utf8, u32 len,
                               u8 *out, u32 out_cap, u32 *out_len,
                               u32 *unmapped_count)
{
    u32 pos = 0, written = 0, unmapped = 0;

    if (utf8 == NULL || out == NULL) return WP_ERR;
    if (tcell_unix_wide_ok()) {
        while (pos < len && written < out_cap) out[written++] = utf8[pos++];
    } else {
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
    for (i = 0; i < len && written < out_cap; i++) {
        u8 seq[4];
        u32 n, k;

        if (native[i] <= 0x7F || tcell_unix_wide_ok()) { out[written++] = native[i]; continue; }
        n = utf8_encode(native[i], seq);
        if (written + n > out_cap) break;
        for (k = 0; k < n; k++) out[written++] = seq[k];
    }
    if (out_len) *out_len = written;
    return WP_OK;
}

/* The text keeps the background already in its cells (a bar's fill, a
   highlighted line), as on DOS. */
wp_status plat_draw_text(plat_gc *gc, plat_font *f, i32 x, i32 y,
                          const u8 *utf8, u32 len, u8 r, u8 g, u8 b)
{
    tcell_font *tf = (tcell_font *)f;
    u32 pos = 0;
    i32 col = x;
    u8 fg;

    WP_UNUSED(gc);
    if (tf == NULL || utf8 == NULL) return WP_ERR;
    fg = tcell_color(r, g, b, 16);
    if (tf->bold) fg |= 0x08;
    while (pos < len) {
        u32 cp, n = utf8_decode(utf8 + pos, len - pos, &cp);
        u8 attr = (u8)((tcell_attr((int)y, (int)col) & 0xF0) | (fg & 0x0F));

        if (n == 0) { tcell_unix_put_cp((int)y, (int)col++, '?', attr); pos++; continue; }
        if (utf8_east_asian_wide(cp)) {
            if (tcell_unix_wide_ok()) {
                tcell_unix_put_cp((int)y, (int)col, cp, attr);
                tcell_unix_put_cp((int)y, (int)col + 1, TCELL_WIDE_NEXT, attr);
            } else {
                tcell_unix_put_cp((int)y, (int)col, '[', attr);
                tcell_unix_put_cp((int)y, (int)col + 1, ']', attr);
            }
            col += 2;
        } else {
            tcell_unix_put_cp((int)y, (int)col++, cp < 0x20 ? (u32)'?' : cp, attr);
        }
        pos += n;
    }
    return WP_OK;
}

/* Shading: a blue background, as on DOS. */
wp_status plat_fill_shade(plat_gc *gc, i32 x, i32 y, i32 w, i32 h, u8 percent)
{
    i32 row, col;

    WP_UNUSED(gc);
    if (percent == 0) return WP_OK;
    for (row = y; row < y + h; row++) {
        for (col = x; col < x + w; col++) tcell_put((int)row, (int)col, ' ', (u8)(0x01 << 4));
    }
    return WP_OK;
}

/* Nothing to draw a line with: a drawing shows as its placeholder. */
wp_status plat_fill_polygon(plat_gc *gc, const i32 *xy, u16 n, u8 r, u8 g, u8 b)
{
    WP_UNUSED(gc); WP_UNUSED(xy); WP_UNUSED(n); WP_UNUSED(r); WP_UNUSED(g); WP_UNUSED(b);
    return WP_OK;
}

wp_status plat_draw_polyline(plat_gc *gc, const i32 *xy, u16 n, i32 width,
                             u8 r, u8 g, u8 b)
{
    WP_UNUSED(gc); WP_UNUSED(xy); WP_UNUSED(n); WP_UNUSED(width);
    WP_UNUSED(r); WP_UNUSED(g); WP_UNUSED(b);
    return WP_OK;
}

wp_status plat_fill_rect(plat_gc *gc, i32 x, i32 y, i32 w, i32 h,
                          u8 r, u8 g, u8 b)
{
    u8 attr = (u8)(tcell_color(r, g, b, 8) << 4);
    i32 row, col;

    WP_UNUSED(gc);
    for (row = y; row < y + h; row++) {
        for (col = x; col < x + w; col++) tcell_put((int)row, (int)col, ' ', attr);
    }
    return WP_OK;
}

wp_status plat_draw_mono(plat_gc *gc, i32 x, i32 y, i32 w, i32 h,
                         const u16 *rows, u32 row_words, u8 r, u8 g, u8 b)
{
    return plat_mono_by_runs(gc, x, y, w, h, rows, row_words, r, g, b);
}

/* The cells reach the terminal when the shell next waits for a key. */
void plat_gc_flush(plat_gc *gc)
{
    WP_UNUSED(gc);
}

/* One screen and no window manager: a placeholder handle, as on DOS. */
typedef struct {
    int dummy;
} unix_window;

wp_status plat_window_create(const u8 *title_utf8, u32 title_len,
                              i32 w, i32 h, plat_window **out)
{
    unix_window *win;

    WP_UNUSED(title_utf8); WP_UNUSED(title_len); WP_UNUSED(w); WP_UNUSED(h);
    if (out == NULL) return WP_ERR;
    win = (unix_window *)mem_alloc((u32)sizeof(unix_window));
    if (win == NULL) return WP_NOMEM;
    *out = (plat_window *)win;
    return WP_OK;
}

void plat_window_destroy(plat_window *w)
{
    mem_free(w);
}

wp_status plat_window_get_gc(plat_window *w, plat_gc **out)
{
    if (w == NULL || out == NULL) return WP_ERR;
    *out = (plat_gc *)w;
    return WP_OK;
}
