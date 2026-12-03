/* SPDX-License-Identifier: LGPL-2.1-or-later */
#include <stddef.h>
#include <i86.h>
#include <conio.h>
#include <string.h>
#include "platform.h"
#include "utf8.h"
#include "metrics_dos_internal.h"
#include "wideglyph.h"

#include "dos_codepages.h"

/* plat_utf8_to_native and plat_native_to_utf8 are code page 437, the
   PC's own: what DOS files and printers take. The SCREEN may differ --
   see "The screen's code page" below. */
/* Code page 437's upper half, 0x80-0xFF, as Unicode: the PC's accented
   letters, box-drawing characters and symbols. */
static const u16 g_cp437_hi[128] = {
    0x00C7, 0x00FC, 0x00E9, 0x00E2, 0x00E4, 0x00E0, 0x00E5, 0x00E7,
    0x00EA, 0x00EB, 0x00E8, 0x00EF, 0x00EE, 0x00EC, 0x00C4, 0x00C5,
    0x00C9, 0x00E6, 0x00C6, 0x00F4, 0x00F6, 0x00F2, 0x00FB, 0x00F9,
    0x00FF, 0x00D6, 0x00DC, 0x00A2, 0x00A3, 0x00A5, 0x20A7, 0x0192,
    0x00E1, 0x00ED, 0x00F3, 0x00FA, 0x00F1, 0x00D1, 0x00AA, 0x00BA,
    0x00BF, 0x2310, 0x00AC, 0x00BD, 0x00BC, 0x00A1, 0x00AB, 0x00BB,
    0x2591, 0x2592, 0x2593, 0x2502, 0x2524, 0x2561, 0x2562, 0x2556,
    0x2555, 0x2563, 0x2551, 0x2557, 0x255D, 0x255C, 0x255B, 0x2510,
    0x2514, 0x2534, 0x252C, 0x251C, 0x2500, 0x253C, 0x255E, 0x255F,
    0x255A, 0x2554, 0x2569, 0x2566, 0x2560, 0x2550, 0x256C, 0x2567,
    0x2568, 0x2564, 0x2565, 0x2559, 0x2558, 0x2552, 0x2553, 0x256B,
    0x256A, 0x2518, 0x250C, 0x2588, 0x2584, 0x258C, 0x2590, 0x2580,
    0x03B1, 0x00DF, 0x0393, 0x03C0, 0x03A3, 0x03C3, 0x00B5, 0x03C4,
    0x03A6, 0x0398, 0x03A9, 0x03B4, 0x221E, 0x03C6, 0x03B5, 0x2229,
    0x2261, 0x00B1, 0x2265, 0x2264, 0x2320, 0x2321, 0x00F7, 0x2248,
    0x00B0, 0x2219, 0x00B7, 0x221A, 0x207F, 0x00B2, 0x25A0, 0x00A0
};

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
        } else {
            u32 k;
            for (k = 0; k < 128 && g_cp437_hi[k] != cp; k++) {}
            if (k < 128) {
                out[written++] = (u8)(0x80 + k);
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

wp_status plat_native_to_utf8(const u8 *native, u32 len,
                               u8 *out, u32 out_cap, u32 *out_len)
{
    u32 i;
    u32 written = 0;

    if (native == NULL || out == NULL) return WP_ERR;

    for (i = 0; i < len && written < out_cap; i++) {
        u8 seq[4];
        u32 n, k;

        if (native[i] <= 0x7F) {
            out[written++] = native[i];
            continue;
        }
        n = utf8_encode(g_cp437_hi[native[i] - 0x80], seq);
        if (written + n > out_cap) break;
        for (k = 0; k < n; k++) out[written++] = seq[k];
    }

    if (out_len) *out_len = written;
    return WP_OK;
}

/* ------------------------------------------------------------------ */
/* The screen's code page                                               */
/* ------------------------------------------------------------------ */

/* A script code page 437 has no room for -- Greek, Cyrillic -- is shown
   the way a DOS machine sold for it showed it: by its own code page (737,
   866) loaded
   into the adapter's font, the same as KEYB/DISPLAY.SYS did. Both keep
   437's box drawing and symbols where they were, so the screen's frame
   is untouched; what they give up is 437's accented Latin letters, which
   draw as their plain letters while one is loaded.

   Which page is loaded follows what is on the screen. Every full
   repaint (the shell's redraw_screen) is a frame: dos_codepage_frame_
   begin, then the drawing, which notes each character 437 lacks and a
   page has, then dos_codepage_frame_end, which loads the page the frame
   needed most -- or 437 again, when it needed none -- and answers whether
   it did, so the shell paints once more with it. One page is loaded at a
   time, so Greek and Cyrillic on one screen show the one there is more
   of; the other draws as its nearest plain letters, or '?'. Characters drawn between
   frames show what the loaded page has, and the next frame settles it.

   The font is built, not shipped: the ROM's own 437 font (INT 10h
   AX=1130h), with the bytes where the page differs drawn from it by
   dos_codepages.h's recipes -- a ROM character the same shape, or one
   of tools/dos_*_glyphs.txt's drawings, with its accent -- and
   loaded with AX=1100h, which leaves the mode and the screen alone.
   VGA (8x16 cells) and EGA (8x14) can; CGA, MDA and Hercules have the
   font in ROM, and keep the plain-letter fallback. */

static u8 g_screen_page;       /* 0: 437; n: dos_codepages[n - 1] */
static u16 g_frame_need[DOS_CODEPAGE_COUNT];   /* characters the frame drew that only page n+1 has */
static u8 g_font_rows = 0xFF;  /* the adapter's cell height, 0 when its font is ROM, 0xFF not asked */
static u8 g_font_buf[128 * 16];

static u8 page_slot(const u16 *hi, u32 cp)
{
    u32 k;

    for (k = 0; k < 128; k++) {
        if (hi[k] == cp) return (u8)(0x80 + k);
    }
    return 0;
}

/* A letter no page has, as the nearest one a page does: Ukrainian
   ghe with upturn as plain ghe, which is how 866 wrote it. */
static u32 near_letter(u32 cp)
{
    if (cp == 0x0490) return 0x0413;
    if (cp == 0x0491) return 0x0433;
    return cp;
}

/* One character for the screen, in the loaded page; notes the pages
   that have it when 437 does not. */
static u8 screen_byte(u32 cp, u32 *unmapped)
{
    const u16 *cur = g_screen_page == 0 ? g_cp437_hi : dos_codepages[g_screen_page - 1].hi;
    u8 b;
    u8 f;

    if (cp <= 0x7F) return (u8)cp;
    cp = near_letter(cp);
    if (page_slot(g_cp437_hi, cp) == 0) {
        u8 i;
        for (i = 0; i < DOS_CODEPAGE_COUNT; i++) {
            if (page_slot(dos_codepages[i].hi, cp) != 0 && g_frame_need[i] != 0xFFFFu) g_frame_need[i]++;
        }
    }
    b = page_slot(cur, cp);
    if (b != 0) return b;
    f = utf8_ascii_fallback(cp);   /* the nearest plain character, if any */
    if (f != 0) return f;
    (*unmapped)++;
    return (u8)'?';
}

/* The adapter's cell height when it takes a loaded font: 16 (VGA) or 14
   (EGA), else 0. AH=12h BL=10h answers BL unchanged on an adapter older
   than the EGA; AX=1130h answers the cell height in CX. */
static u8 font_rows(void)
{
    union REGPACK rp;

    if (g_font_rows != 0xFF) return g_font_rows;
    g_font_rows = 0;
    memset(&rp, 0, sizeof(rp));
    rp.h.ah = 0x12;
    rp.h.bl = 0x10;
    intr(0x10, &rp);
    if (rp.h.bl == 0x10) return 0;
    memset(&rp, 0, sizeof(rp));
    rp.w.ax = 0x1130;
    rp.h.bh = 0x00;
    intr(0x10, &rp);
    if (rp.w.cx == 16 || rp.w.cx == 14) g_font_rows = (u8)rp.w.cx;
    return g_font_rows;
}

/* The ROM's 437 font at this cell height: AX=1130h, BH=06h for 8x16,
   02h for 8x14, answers it in ES:BP. */
static const u8 __far *rom_font(u8 rows)
{
    union REGPACK rp;

    memset(&rp, 0, sizeof(rp));
    rp.w.ax = 0x1130;
    rp.h.bh = (u8)(rows == 16 ? 0x06 : 0x02);
    intr(0x10, &rp);
    return (const u8 __far *)MK_FP(rp.w.es, rp.w.bp);
}

/* A capital a column narrower, moved right two, for its tonos: the
   column dropped is the one most like the column left of it, the
   nearer the middle the better -- a stroke's width, never its end. */
static void narrow_cell(u8 *cell, u8 rows)
{
    u8 best_col = 3, best_diff = 0xFF;
    u8 c, r;

    for (c = 1; c <= 6; c++) {
        u8 diff = 0;
        for (r = 0; r < rows; r++) {
            u8 here = (u8)((cell[r] >> (7 - c)) & 1u);
            u8 left = (u8)((cell[r] >> (8 - c)) & 1u);
            if (here != left) diff++;
        }
        if (diff < best_diff || (diff == best_diff &&
                                 (c > 3 ? c - 3 : 3 - c) < (best_col > 3 ? best_col - 3 : 3 - best_col))) {
            best_diff = diff;
            best_col = c;
        }
    }
    for (r = 0; r < rows; r++) {
        u8 keep = (u8)(0xFFu << (8 - best_col));             /* the columns left of it */
        u8 b = (u8)((cell[r] & keep) | ((u8)(cell[r] << 1) & (u8)~keep));
        cell[r] = (u8)(b >> 2);
    }
}

static void load_page(u8 page)
{
    u8 rows = font_rows();
    const u8 __far *rom = rom_font(rows);
    union REGPACK rp;
    u32 i;
    u8 r;

    for (i = 0; i < 128u * rows; i++) g_font_buf[i] = rom[0x80u * rows + i];
    if (page != 0) {
        const dos_codepage *cpg = &dos_codepages[page - 1];
        const u8 *art = rows == 16 ? &dos_art16[0][0] : &dos_art14[0][0];

        for (i = 0; i < cpg->recipe_count; i++) {
            const dos_glyph_recipe *rc = &cpg->recipes[i];
            u8 *cell = &g_font_buf[(u32)(rc->slot - 0x80) * rows];

            for (r = 0; r < rows; r++) {
                cell[r] = (rc->kind & DOS_GLYPH_ART) ? art[(u32)rc->src * rows + r]
                                                     : rom[(u32)rc->src * rows + r];
            }
            if (rc->kind & DOS_GLYPH_NARROW) narrow_cell(cell, rows);
            if (rc->over != DOS_GLYPH_NONE) {
                for (r = 0; r < rows; r++) cell[r] |= art[(u32)rc->over * rows + r];
            }
        }
    }
    memset(&rp, 0, sizeof(rp));
    rp.w.ax = 0x1100;            /* load a user font, the mode left as it is */
    rp.h.bh = rows;
    rp.h.bl = 0;                 /* font block 0, the one shown */
    rp.w.cx = 128;
    rp.w.dx = 0x80;
    rp.w.es = FP_SEG(g_font_buf);
    rp.w.bp = FP_OFF(g_font_buf);
    intr(0x10, &rp);
    g_screen_page = page;
}

/* ------------------------------------------------------------------ */
/* The second font: wide characters (M27 T27.5)                         */
/* ------------------------------------------------------------------ */

/* Text mode has 256 characters; an EGA or VGA can show 512, the second
   256 where bit 3 of a cell's attribute is set. Japanese is drawn from
   those: a wide character is two cells, so 128 of them, read from
   WPCJK.FNT (wideglyph.h). Each frame counts the wide characters it
   draws and frame_end gives the slots to the 128 it has most of, leaving
   one already loaded where it is; what has no slot, or no drawing, is
   shown as "[]". A glyph's blank half needs no slot: it is a space. On
   an adapter that takes no font, a wide character is "?" and a space.

   Bit 3 is also the bright bit, so while the second font is on no cell
   may be bright: the colour planes are masked to the plain eight, bold
   text takes another colour, and every attribute anyone writes goes
   through dos_attr. On a VGA the cells go 8 dots wide, as an EGA's are:
   at 9 the two halves of a character stood a blank column apart. */

#define WIDE_PAIRS 128
#define WIDE_SEEN  192          /* different wide characters counted a frame */
#define WIDE_NO_GLYPH 0x8000u   /* in g_pair_bits: the file has none */

static wp_bool g_wide_on = WP_FALSE;
static u16 g_pair_cp[WIDE_PAIRS];        /* the character in each slot, 0 none */
static u16 g_pair_bits[WIDE_PAIRS];      /* bit 0 its left half has ink, bit 1 its right */
static u16 g_seen_cp[WIDE_SEEN];
static u16 g_seen_n[WIDE_SEEN];
static u16 g_seen_count;

wp_bool dos_wide_on(void)
{
    return g_wide_on;
}

u8 dos_attr(u8 attr)
{
    u8 bg, fg;

    if (!g_wide_on || !(attr & 0x08)) return attr;
    bg = (u8)((attr >> 4) & 0x07);
    fg = (u8)(attr & 0x07);
    /* Bright white and dark grey have no plain twin of their own: cyan
       on a dark ground, blue on grey, so a bold word or a menu's letter
       still stands out. */
    if (fg == 7) fg = (u8)(bg == 7 || bg == 3 ? 1 : 3);
    if (fg == 0) fg = (u8)(bg == 7 ? 1 : 7);
    if (fg == bg) fg = (u8)(bg == 7 ? 0 : 7);
    return (u8)((attr & 0xF0) | fg);
}

static void note_wide(u32 cp)
{
    u16 i;

    if (cp > 0xFFFFu) return;
    for (i = 0; i < g_seen_count; i++) {
        if (g_seen_cp[i] == (u16)cp) {
            if (g_seen_n[i] != 0xFFFFu) g_seen_n[i]++;
            return;
        }
    }
    if (g_seen_count < WIDE_SEEN) {
        g_seen_cp[g_seen_count] = (u16)cp;
        g_seen_n[g_seen_count++] = 1;
    }
}

static i16 pair_of(u32 cp)
{
    i16 i;

    if (cp == 0 || cp > 0xFFFFu) return -1;
    for (i = 0; i < WIDE_PAIRS; i++) if (g_pair_cp[i] == (u16)cp) return i;
    return -1;
}

/* Attribute bit 3 picks the second font (on) or brightness (off). */
static void font_select(wp_bool on)
{
    union REGPACK rp;

    memset(&rp, 0, sizeof(rp));
    rp.w.ax = 0x1103;
    rp.h.bl = (u8)(on ? 0x04 : 0x00);      /* bit 3 clear: block 0; set: block 1 */
    intr(0x10, &rp);
    memset(&rp, 0, sizeof(rp));
    rp.w.ax = 0x1000;                      /* the attribute controller's plane mask */
    rp.h.bl = 0x12;
    rp.h.bh = (u8)(on ? 0x07 : 0x0F);
    intr(0x10, &rp);
}

/* A VGA's cells 8 dots wide, or 9 again: the dot clock, the sequencer's
   8/9 bit and the pel panning that goes with it. */
static void vga_dots(wp_bool eight)
{
    u8 misc, mode;

    if (font_rows() != 16) return;         /* an EGA's are 8 already */
    outp(0x3C4, 0x00); outp(0x3C5, 0x01);  /* hold the sequencer */
    misc = (u8)inp(0x3CC);
    outp(0x3C2, eight ? (misc & ~0x0C) : ((misc & ~0x0C) | 0x04));
    outp(0x3C4, 0x01);
    mode = (u8)inp(0x3C5);
    outp(0x3C5, eight ? (mode | 0x01) : (mode & ~0x01));
    outp(0x3C4, 0x00); outp(0x3C5, 0x03);
    (void)inp(0x3DA);
    outp(0x3C0, 0x33);                     /* panning, the screen left on */
    outp(0x3C0, eight ? 0x00 : 0x08);
}

/* Slot's glyph into the second font. */
static void load_pair(i16 slot, const u16 *glyph)
{
    union REGPACK rp;
    u8 rows = font_rows(), r;
    u16 left = 0, right = 0;

    for (r = 0; r < rows; r++) {
        u16 bits = rows == 16 ? glyph[r] : glyph[r + 1];
        if (rows == 14) {                  /* the outer rows joined to their neighbours */
            if (r == 0) bits |= glyph[0];
            if (r == 13) bits |= glyph[15];
        }
        g_font_buf[r] = (u8)(bits >> 8);
        g_font_buf[rows + r] = (u8)bits;
        left |= (u16)(bits >> 8);
        right |= (u16)(bits & 0xFF);
    }
    g_pair_bits[slot] = (u16)((left != 0 ? 1 : 0) | (right != 0 ? 2 : 0));
    memset(&rp, 0, sizeof(rp));
    rp.w.ax = 0x1100;
    rp.h.bh = rows;
    rp.h.bl = 1;
    rp.w.cx = 2;
    rp.w.dx = (u16)(slot * 2);
    rp.w.es = FP_SEG(g_font_buf);
    rp.w.bp = FP_OFF(g_font_buf);
    intr(0x10, &rp);
}

/* The frame's wide characters into slots; WP_TRUE when that changed what
   the screen would show. */
static wp_bool wide_frame_end(void)
{
    static u8 keep[WIDE_PAIRS];
    wp_bool changed = WP_FALSE;
    u16 n, i;

    if (g_seen_count == 0) {
        if (!g_wide_on) return WP_FALSE;
        g_wide_on = WP_FALSE;
        font_select(WP_FALSE);
        vga_dots(WP_FALSE);
        return WP_TRUE;
    }
    if (font_rows() == 0) return WP_FALSE;
    /* The most used first: at most 192, so a plain selection sort. */
    for (n = 0; n < g_seen_count && n < WIDE_PAIRS; n++) {
        u16 best = n, t;
        for (i = (u16)(n + 1); i < g_seen_count; i++) if (g_seen_n[i] > g_seen_n[best]) best = i;
        t = g_seen_cp[n]; g_seen_cp[n] = g_seen_cp[best]; g_seen_cp[best] = t;
        t = g_seen_n[n]; g_seen_n[n] = g_seen_n[best]; g_seen_n[best] = t;
    }
    memset(keep, 0, sizeof(keep));
    for (i = 0; i < n; i++) {
        i16 s = pair_of(g_seen_cp[i]);
        if (s >= 0) keep[s] = 1;
    }
    {
        i16 s = 0;
        for (i = 0; i < n; i++) {
            const u16 *g;
            if (pair_of(g_seen_cp[i]) >= 0) continue;
            while (s < WIDE_PAIRS && keep[s]) s++;
            if (s >= WIDE_PAIRS) break;
            keep[s] = 1;
            g_pair_cp[s] = g_seen_cp[i];
            g = rp_wide_rows(g_seen_cp[i]);
            if (g != NULL) load_pair(s, g);
            else g_pair_bits[s] = WIDE_NO_GLYPH;
            changed = WP_TRUE;
        }
    }
    if (!g_wide_on) {
        g_wide_on = WP_TRUE;
        font_select(WP_TRUE);
        vga_dots(WP_TRUE);
        changed = WP_TRUE;
    }
    return changed;
}

void dos_codepage_frame_begin(void)
{
    u8 i;

    g_seen_count = 0;
    for (i = 0; i < DOS_CODEPAGE_COUNT; i++) g_frame_need[i] = 0;
}

wp_bool dos_codepage_frame_end(void)
{
    u8 want = 0, i;
    u16 most = 0;
    wp_bool wide = wide_frame_end();

    /* the page with the most; on a tie, the one loaded stays */
    for (i = 0; i < DOS_CODEPAGE_COUNT; i++) {
        if (g_frame_need[i] > most ||
            (g_frame_need[i] == most && most != 0 && g_screen_page == i + 1)) {
            most = g_frame_need[i];
            want = (u8)(i + 1);
        }
    }
    if (want == g_screen_page) return wide;
    if (font_rows() == 0) return wide;
    load_page(want);
    if (g_wide_on) font_select(WP_TRUE);   /* a BIOS may take it back with the font */
    return WP_TRUE;
}

u16 dos_codepage_shown(void)
{
    return g_screen_page == 0 ? 437 : dos_codepages[g_screen_page - 1].number;
}

void dos_codepage_reset(void)
{
    if (g_wide_on) {
        g_wide_on = WP_FALSE;
        font_select(WP_FALSE);
        vga_dots(WP_FALSE);
    }
    if (g_screen_page != 0) load_page(0);
    rp_wide_release();
}

/* r,g,b -> nearest of the 16 real, standard CGA/EGA/VGA text-mode
   colors (squared RGB distance) -- unlike the monochrome ST/Mac
   backends' own luminance-threshold approximations, DOS text mode
   genuinely has this many real colors available, so a real nearest-
   match is both possible and worthwhile here. */
static const u8 dos_palette[16][3] = {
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
static u8 rgb_to_dos_color(u8 r, u8 g, u8 b, u8 count)
{
    u32 best_dist = 0xFFFFFFFFul;
    u8 best = 0;
    u8 i;

    for (i = 0; i < count; i++) {
        i32 dr = (i32)r - (i32)dos_palette[i][0];
        i32 dg = (i32)g - (i32)dos_palette[i][1];
        i32 db = (i32)b - (i32)dos_palette[i][2];
        u32 dist = (u32)(dr * dr + dg * dg + db * db);

        if (dist < best_dist) {
            best_dist = dist;
            best = i;
        }
    }
    return best;
}

static unsigned char __far *dos_video_mem(void)
{
    return (unsigned char __far *)MK_FP(0xB800, 0);
}

static void dos_put_cell(i32 col, i32 row, u8 ch, u8 attr)
{
    unsigned char __far *vmem = dos_video_mem();
    i32 offset;

    if (col < 0 || col >= DOS_SCREEN_COLS || row < 0 || row >= DOS_SCREEN_ROWS) return;
    offset = (row * DOS_SCREEN_COLS + col) * 2;
    vmem[offset] = ch;
    vmem[offset + 1] = attr;
}

/* Reads back a cell's CURRENT attribute byte -- plat_draw_text uses
   just the background nibble from this (see its own comment) so text
   drawn over an already-painted background (plat_fill_rect's own
   status-line bar, a highlighted line) doesn't stomp it to black. */
static u8 dos_get_cell_attr(i32 col, i32 row)
{
    unsigned char __far *vmem = dos_video_mem();
    i32 offset;

    if (col < 0 || col >= DOS_SCREEN_COLS || row < 0 || row >= DOS_SCREEN_ROWS) return 0x00;
    offset = (row * DOS_SCREEN_COLS + col) * 2;
    return vmem[offset + 1];
}

/* gc is unused -- there is exactly one screen and one fixed B800
   segment on this backend, no per-window/per-context state to carry
   (see platform/dos/app_shell_internal.h's own note on plat_window_
   create). */
wp_status plat_draw_text(plat_gc *gc, plat_font *f, i32 x, i32 y,
                          const u8 *utf8, u32 len, u8 r, u8 g, u8 b)
{
    dos_font *df = (dos_font *)f;
    u8 fg;
    u32 pos = 0, unmapped = 0;
    i32 col = x;

    WP_UNUSED(gc);
    if (df == NULL || utf8 == NULL) return WP_ERR;

    fg = rgb_to_dos_color(r, g, b, 16);
    if (df->bold) fg |= 0x08;  /* intensity bit -- the standard DOS-text-mode "bold" convention */

    /* Preserves whatever background is already at each cell (a plain
       black document-body cell, or a status-line bar's own fill --
       see dos_get_cell_attr's own comment) instead of forcing black --
       a real bug found and fixed during Phase 5 visual verification:
       status-line text was rendering as solid black-on-black (its own
       PREVIOUSLY-drawn light-gray fill silently overwritten by a hard-
       coded black background here) and so was completely invisible. */
    while (pos < len) {
        u32 cp, n = utf8_decode(utf8 + pos, len - pos, &cp);
        u8 attr = dos_attr((u8)((dos_get_cell_attr(col, y) & 0xF0) | (fg & 0x0F)));

        if (n == 0) {
            dos_put_cell(col++, y, '?', attr);
            pos++;
            continue;
        }
        if (utf8_east_asian_wide(cp)) {
            i16 s = g_wide_on ? pair_of(cp) : -1;
            /* A character half off the screen's edge is not drawn. */
            note_wide(cp);
            if (s >= 0 && g_pair_bits[s] != WIDE_NO_GLYPH && col + 1 < DOS_SCREEN_COLS) {
                u16 ink = g_pair_bits[s];
                dos_put_cell(col, y, (u8)((ink & 1) ? s * 2 : ' '), (u8)((ink & 1) ? attr | 0x08 : attr));
                dos_put_cell(col + 1, y, (u8)((ink & 2) ? s * 2 + 1 : ' '), (u8)((ink & 2) ? attr | 0x08 : attr));
            } else {
                dos_put_cell(col, y, (u8)(font_rows() != 0 ? '[' : '?'), attr);
                dos_put_cell(col + 1, y, (u8)(font_rows() != 0 ? ']' : ' '), attr);
            }
            col += 2;
        } else {
            dos_put_cell(col++, y, screen_byte(cp, &unmapped), attr);
        }
        pos += n;
    }
    return WP_OK;
}

/* Shading in text mode: a blue background. The screen's text is light
   grey, and a grey background of any useful shade would hide it; text
   drawn after keeps the background (plat_draw_text). */
wp_status plat_fill_shade(plat_gc *gc, i32 x, i32 y, i32 w, i32 h, u8 percent)
{
    i32 row, col;

    WP_UNUSED(gc);
    if (percent == 0) return WP_OK;
    for (row = y; row < y + h; row++) {
        for (col = x; col < x + w; col++) dos_put_cell(col, row, ' ', (u8)(0x01 << 4));
    }
    return WP_OK;
}

/* Vector drawing (platform.h): text mode has nothing to draw a line
   with; RetroWP shows a drawing as a labelled placeholder, as it does a
   picture. */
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
    u8 bg = rgb_to_dos_color(r, g, b, 8);
    u8 attr = (u8)(bg << 4);  /* black foreground on the requested background */
    i32 row, col;

    WP_UNUSED(gc);

    for (row = y; row < y + h; row++) {
        for (col = x; col < x + w; col++) {
            dos_put_cell(col, row, ' ', attr);
        }
    }
    return WP_OK;
}

/* Direct video-memory writes are visible the instant they happen --
   nothing to flush. */
/* No blit worth having here: plat_draw_mono run by run. */
wp_status plat_draw_mono(plat_gc *gc, i32 x, i32 y, i32 w, i32 h,
                         const u16 *rows, u32 row_words, u8 r, u8 g, u8 b)
{
    return plat_mono_by_runs(gc, x, y, w, h, rows, row_words, r, g, b);
}

void plat_gc_flush(plat_gc *gc)
{
    WP_UNUSED(gc);
}

/* There is exactly one screen and no window manager -- plat_window_
   create just returns a placeholder handle so callers have something
   non-NULL to hold and eventually destroy, mirroring every other
   backend's plat_window contract without pretending DOS has real
   multi-window state to track. Deliberately does NOT set video mode
   itself (ignoring the requested title/w/h, which have no real
   DOS-text-mode equivalent either): a real bug, found directly during
   Phase 2 visual verification, not assumed -- BIOS INT 10h's video-
   mode-set service always blanks the display as a side effect, even
   when re-requesting the mode already active, so a plat_window_create
   call made AFTER app_shell.c's own startup set_text_mode() (e.g. this
   backend's render_fixture_paragraph, which creates its own window
   partway through a render) was wiping out everything drawn so far --
   the title bar included. Video mode is set exactly once, at startup,
   by whoever owns that sequence; plat_window_create must never repeat
   it. */
typedef struct {
    int dummy;
} dos_window;

wp_status plat_window_create(const u8 *title_utf8, u32 title_len,
                              i32 w, i32 h, plat_window **out)
{
    dos_window *win;

    WP_UNUSED(title_utf8);
    WP_UNUSED(title_len);
    WP_UNUSED(w);
    WP_UNUSED(h);

    if (out == NULL) return WP_ERR;

    win = (dos_window *)mem_alloc((u32)sizeof(dos_window));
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
    *out = (plat_gc *)w;  /* no real per-context state needed -- see above */
    return WP_OK;
}
