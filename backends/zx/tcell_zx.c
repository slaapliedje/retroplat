/* SPDX-License-Identifier: LGPL-2.1-or-later */
#include <stdlib.h>
#include "platform.h"
#include "tcell.h"
#include "tcell_zx.h"
#include "font4x8.h"

/* The text-cell screen on a ZX Spectrum (48K, 128K, +2, +3, and the
   Next in its Spectrum modes): 64 columns of 4x8 cells drawn into the
   ULA's bitmap at 0x4000, with this backend's own font (font4x8.h).
   Built with RP_ZX_NEXT it is instead the Spectrum Next's tilemap, 80
   columns (see "The Next" below).

   Colour is the Spectrum's attribute: one ink and one paper for each
   8x8 square, which here is two cells. The pair takes its colours from
   one of the two (the left, unless it is a blank and the right is
   not); a cell whose colours are the other way round from the pair's
   -- light on dark where the pair is dark on light -- is drawn with its
   pixels inverted, so a highlighted cell beside a plain one still
   shows. What cannot show is two different inks side by side.

   The cells kept here (g_ch, g_at) are the truth; the screen is drawn
   from them as each changes. */

#ifdef RP_ZX_NEXT
/* The Next keeps no copy of the characters: the tilemap holds each one
   as it is, in its cell's first byte (0x4000, see "The Next" below). */
#define CH(i) (((u8 *)0x4000u)[(u16)(i) << 1])
#else
static u8 g_ch[ZX_ROWS * ZX_COLS];
#define CH(i) g_ch[i]
#endif
static u8 g_at[ZX_ROWS * ZX_COLS];
static int g_cur_row = -1, g_cur_col = -1;
static wp_bool g_cur_on = WP_TRUE;     /* shown from the start (tcell.h) */
static u8 *g_keep[2];
static u16 g_keep_cap[2];

#define CELL(r, c) ((u16)(r) * ZX_COLS + (u16)(c))

/* The PC's colour numbers (tcell.h) as the Spectrum's: the PC's are
   blue, green, red in bits 0-2, the Spectrum's blue, red, green. */
static const u8 g_zxcol[8] = { 0, 1, 4, 5, 2, 3, 6, 7 };

u32 zx_frames(void)
{
    volatile u8 *f = (volatile u8 *)23672u;
    u32 a, b;

    /* The interrupt may change it between the bytes: read until two
       readings agree. */
    do {
        a = (u32)f[0] | ((u32)f[1] << 8) | ((u32)f[2] << 16);
        b = (u32)f[0] | ((u32)f[1] << 8) | ((u32)f[2] << 16);
    } while (a != b);
    return a;
}

#ifndef RP_ZX_NEXT
static u8 *bitmap_at(int row, u8 line, u8 k)
{
    return (u8 *)(0x4000u | ((u16)(row & 0x18) << 8) | ((u16)line << 8)
                  | ((u16)(row & 7) << 5) | k);
}

/* Is the cell light-on-dark the other way from the pair's colours? */
static wp_bool reversed(u8 attr, u8 ink, u8 paper)
{
    u8 f = g_zxcol[attr & 7], b = g_zxcol[(attr >> 4) & 7];
    return (wp_bool)((b > f) != (paper > ink));
}

static void draw_pair(int row, u8 k)
{
    u16 i = CELL(row, k * 2);
    u8 base = g_at[i];
    u8 ink, paper, line;
    wp_bool inv0, inv1;
    const u8 *g0, *g1;
    u8 under0 = 0, under1 = 0;

    if (g_ch[i] == ' ' && g_ch[i + 1] != ' ') base = g_at[i + 1];
    ink = g_zxcol[base & 7];
    paper = g_zxcol[(base >> 4) & 7];
    inv0 = (g_at[i] & 0x7F) == (base & 0x7F) ? WP_FALSE : reversed(g_at[i], ink, paper);
    inv1 = (g_at[i + 1] & 0x7F) == (base & 0x7F) ? WP_FALSE : reversed(g_at[i + 1], ink, paper);
    g0 = zx_font4x8[g_ch[i]];
    g1 = zx_font4x8[g_ch[i + 1]];
    if (g_cur_on && g_cur_row == row) {
        if (g_cur_col == k * 2) under0 = 0x0F;
        if (g_cur_col == k * 2 + 1) under1 = 0x0F;
    }
    for (line = 0; line < 8; line++) {
        u8 n0 = (u8)((line & 1) ? (g0[line >> 1] & 0x0F) : (g0[line >> 1] >> 4));
        u8 n1 = (u8)((line & 1) ? (g1[line >> 1] & 0x0F) : (g1[line >> 1] >> 4));
        if (inv0) n0 ^= 0x0F;
        if (inv1) n1 ^= 0x0F;
        if (line == 7) { n0 ^= under0; n1 ^= under1; }
        *bitmap_at(row, line, k) = (u8)((n0 << 4) | n1);
    }
    *(u8 *)(0x5800u + (u16)row * 32 + k) =
        (u8)(((base & 0x08) ? 0x40 : 0) | (paper << 3) | ink);
}

#else
/* -- The Next -----------------------------------------------------------

   The Next's tilemap in its 80x32 text mode: each cell a byte naming its
   glyph and a byte naming a pair of colours, the glyphs one bit deep, 8x8,
   drawn from this backend's 4x8 font with each pixel doubled across.
   Text mode takes a cell's colour from the tilemap palette at (attribute
   AND 0xFE) for paper and that plus one for ink, so the 128 pairs are
   every PC ink (16) on every PC paper (8): the pair for paper p and ink
   i is (p * 16 + i), its attribute twice that.

   Everything lives in the ULA's 16K bank, at the ULA's own screen, whose
   output is turned off: the tilemap at 0x4000 (24 rows of 80 cells, two
   bytes each, 0x4000-0x4EFF) and the glyphs at 0x4F00 (256 of 8 bytes,
   to 0x56FF). The tilemap's other eight rows would read the glyphs, so
   the clip window shows only the 24, centred in the 256 lines by the
   tilemap's Y offset. The caret is the cell's colours swapped.

   NextReg numbers and bits are the Next's own (the user manual's
   "Next Registers" chapter): 0x07 CPU speed, 0x1B tilemap clip window,
   0x1C clip index reset, 0x2F-0x31 tilemap offsets, 0x40-0x43 palette,
   0x4A fallback colour, 0x68 ULA control, 0x6B tilemap control,
   0x6C default attribute, 0x6E tilemap base, 0x6F glyph base. */

#define NEXT_REG_SELECT 0x243Bu
#define NEXT_REG_ACCESS 0x253Bu
#define TILEMAP ((u8 *)0x4000u)
#define GLYPHS  ((u8 *)0x4F00u)

static u8 g_saved_speed;

static void nextreg(u8 reg, u8 val)
{
    outp(NEXT_REG_SELECT, reg);
    outp(NEXT_REG_ACCESS, val);
}

static u8 nextreg_get(u8 reg)
{
    outp(NEXT_REG_SELECT, reg);
    return (u8)inp(NEXT_REG_ACCESS);
}

/* The PC's sixteen colours (tcell.h's numbering) as the Next's 8-bit
   RRRGGGBB. */
static const u8 g_next_rgb[16] = {
    0x00, 0x02, 0x14, 0x16, 0xA0, 0xA2, 0xA8, 0xB6,
    0x6D, 0x6F, 0x7D, 0x7F, 0xED, 0xEF, 0xFC, 0xFF
};

static void draw_cell(int row, int col)
{
    u16 i = CELL(row, col);
    u8 at = g_at[i];
    u8 ink = (u8)(at & 0x0F), paper = (u8)((at >> 4) & 0x07);
    u8 *t = TILEMAP + i * 2u;

    if (g_cur_on && g_cur_row == row && g_cur_col == col) {
        u8 x = ink;
        ink = (u8)(paper | (ink & 0x08));   /* paper as ink, bright as it was */
        paper = (u8)(x & 0x07);
    }
    t[1] = (u8)(((paper << 4) | ink) << 1);
}

/* -- Saved screens in the Next's own memory --

   A whole screen of 80 columns is 3,840 bytes, too much for a program's
   heap below 64K. Under NextZXOS the two keep slots go instead in one 8K
   page of the Next's RAM, asked of NextZXOS (IDE_BANK, 0x01BD, through
   esxDOS's M_P3DOS, rst 8 / 0x94, called the way z88dk's +zxn library
   calls it), slot 0 at its start and slot 1 4K in. The page is put in the
   CPU's view at 0x2000-0x3FFF (MMU slot 1, NextReg 0x51, over the ROM)
   only while it is copied to or from, with interrupts off, and the ROM
   put back. Without NextZXOS (rst 8 would land in the 48K ROM's error
   handler, so it is not called unless the DivMMC automaps: NextReg 0x06
   or 0x0A, bit 4), or if NextZXOS has no page to give, the slots come
   from the heap as on any Spectrum. */

#define KEEP_WINDOW ((u8 *)0x2000u)

static u8 g_kpage;            /* the page, 0 for none */
static u8 g_kused[2];         /* rows a slot holds */
static u8 g_ide_e, g_ide_l, g_ide_ok;

/* IDE_BANK with H = 0 (the Next's RAM), L = g_ide_l (1 allocate, 3
   free) and E = g_ide_e (the page to free). Answers g_ide_ok and, on an
   allocation, the page in g_ide_e. */
static void ide_bank(void) __naked
{
#asm
    push ix
    exx
    push bc
    push de
    push hl
    exx
    ld a,(_g_ide_e)
    ld e,a
    ld a,(_g_ide_l)
    ld l,a
    ld h,0
    push hl
    pop ix
    exx
    ld de,$01BD
    ld c,7
    rst 8
    defb $94
    ld a,0
    jr nc,ide_bank_done
    ld a,e
    ld (_g_ide_e),a
    ld a,1
ide_bank_done:
    ld (_g_ide_ok),a
    exx
    pop hl
    pop de
    pop bc
    exx
    pop ix
    ret
#endasm
}

static void kpage_alloc(void)
{
    g_kpage = 0;
    if (!((nextreg_get(0x06) | nextreg_get(0x0A)) & 0x10)) return;
    g_ide_l = 1;
    g_ide_e = 0;
    ide_bank();
    /* Pages 0-15 are the 128K machine's own; NextZXOS hands out pages
       above those, so anything else is not an answer to trust. */
    if (g_ide_ok && g_ide_e >= 16 && g_ide_e != 0xFF) g_kpage = g_ide_e;
}

u8 tcell_zx_keep_page(void)
{
    return g_kpage;
}

static void kpage_free(void)
{
    if (g_kpage == 0) return;
    g_ide_l = 3;
    g_ide_e = g_kpage;
    ide_bank();
    g_kpage = 0;
}

static u8 g_kslot1;

static void kpage_in(void)
{
#asm
    di
#endasm
    g_kslot1 = nextreg_get(0x51);
    nextreg(0x51, g_kpage);
}

static void kpage_out(void)
{
    nextreg(0x51, g_kslot1);
#asm
    ei
#endasm
}

static void next_open(void)
{
    u16 c, i;
    u8 line;

    g_saved_speed = (u8)(nextreg_get(0x07) & 0x03);
    nextreg(0x07, 0x03);                 /* 28 MHz */

    /* The glyphs: each 4-pixel half-row of font4x8 doubled to 8. */
    for (c = 0; c < 256u; c++) {
        for (line = 0; line < 8; line++) {
            u8 n = (u8)((line & 1) ? (zx_font4x8[c][line >> 1] & 0x0F)
                                   : (zx_font4x8[c][line >> 1] >> 4));
            u8 w = 0;
            if (n & 8) w |= 0xC0;
            if (n & 4) w |= 0x30;
            if (n & 2) w |= 0x0C;
            if (n & 1) w |= 0x03;
            GLYPHS[c * 8u + line] = w;
        }
    }

    /* The tilemap's first palette: paper then ink, for each pair. */
    nextreg(0x43, 0x30);
    nextreg(0x40, 0);
    for (i = 0; i < 128u; i++) {
        nextreg(0x41, g_next_rgb[(i >> 4) & 0x07]);
        nextreg(0x41, g_next_rgb[i & 0x0F]);
    }

    nextreg(0x6E, 0x00);                 /* tilemap at 0x4000 */
    nextreg(0x6F, 0x0F);                 /* glyphs at 0x4F00 */
    nextreg(0x6C, 0x00);
    nextreg(0x2F, 0); nextreg(0x30, 0);  /* no X offset */
    nextreg(0x31, 224);                  /* line 32 shows tilemap line 0 */
    nextreg(0x1C, 0x08);                 /* the tilemap clip index from X1 */
    nextreg(0x1B, 0); nextreg(0x1B, 159);
    nextreg(0x1B, 32); nextreg(0x1B, 223);
    nextreg(0x4A, 0x00);                 /* black where nothing is drawn */
    nextreg(0x68, (u8)(nextreg_get(0x68) | 0x80));   /* the ULA off */
    nextreg(0x6B, 0xC9);                 /* on, 80x32, attributes, text mode, over the ULA */
    kpage_alloc();
}

static void next_close(void)
{
    kpage_free();
    nextreg(0x6B, 0x00);
    nextreg(0x68, (u8)(nextreg_get(0x68) & 0x7F));
    nextreg(0x07, g_saved_speed);
}

#endif

#ifdef RP_ZX_NEXT
#define DRAW(r, c) draw_cell((r), (c))
#else
#define DRAW(r, c) draw_pair((r), (u8)((c) >> 1))
#endif

int tcell_cols(void) { return ZX_COLS; }
int tcell_rows(void) { return ZX_ROWS; }

void tcell_put(int row, int col, u8 ch, u8 attr)
{
    u16 i;

    if (row < 0 || row >= ZX_ROWS || col < 0 || col >= ZX_COLS) return;
    i = CELL(row, col);
    if (CH(i) == ch && g_at[i] == attr) return;
    CH(i) = ch;
    g_at[i] = attr;
    DRAW(row, col);
}

u8 tcell_attr(int row, int col)
{
    if (row < 0 || row >= ZX_ROWS || col < 0 || col >= ZX_COLS) return 0;
    return g_at[CELL(row, col)];
}

void tcell_set_attr(int row, int col, u8 attr)
{
    if (row < 0 || row >= ZX_ROWS || col < 0 || col >= ZX_COLS) return;
    tcell_put(row, col, CH(CELL(row, col)), attr);
}

/* The caret is an underline: the cell's bottom row of pixels inverted. */
void tcell_cursor(int row, int col)
{
    int r0 = g_cur_row, c0 = g_cur_col;

    g_cur_row = row;
    g_cur_col = col;
    if (r0 >= 0 && r0 < ZX_ROWS && c0 >= 0 && c0 < ZX_COLS) DRAW(r0, c0);
    if (row >= 0 && row < ZX_ROWS && col >= 0 && col < ZX_COLS) DRAW(row, col);
}

void tcell_cursor_show(wp_bool show)
{
    g_cur_on = show;
    tcell_cursor(g_cur_row, g_cur_col);
}

static u16 keep_rows(int slot)
{
    return (u16)(slot == 0 ? ZX_ROWS : TCELL_KEEP_ROWS);
}

/* Room for `rows` rows in a slot: grown as a box needs more, never the
   most a slot could ever hold, since a Spectrum has little to spare. */
static wp_bool keep_room(int slot, u16 rows)
{
    u16 need = (u16)(rows * ZX_COLS * 2u);

    if (g_keep_cap[slot] >= need) return WP_TRUE;
    if (g_keep[slot] != NULL) { mem_free(g_keep[slot]); g_keep[slot] = NULL; g_keep_cap[slot] = 0; }
    g_keep[slot] = (u8 *)mem_alloc((u32)need);
    if (g_keep[slot] == NULL) return WP_FALSE;
    g_keep_cap[slot] = need;
    return WP_TRUE;
}

void tcell_keep(int slot, int top, int rows)
{
    u16 n, i, from;

    if (slot < 0 || slot > 1 || top < 0) return;
    if (rows > (int)keep_rows(slot)) rows = (int)keep_rows(slot);
    if (top + rows > ZX_ROWS) rows = ZX_ROWS - top;
    if (rows <= 0) return;
#ifdef RP_ZX_NEXT
    if (g_kpage != 0) {
        u8 *k = KEEP_WINDOW + (slot ? 0x1000u : 0u);
        n = (u16)rows * ZX_COLS;
        from = CELL(top, 0);
        kpage_in();
        for (i = 0; i < n; i++) { k[i] = CH(from + i); k[n + i] = g_at[from + i]; }
        kpage_out();
        g_kused[slot] = (u8)rows;
        return;
    }
#endif
    if (!keep_room(slot, (u16)rows)) return;
    n = (u16)rows * ZX_COLS;
    from = CELL(top, 0);
    for (i = 0; i < n; i++) {
        g_keep[slot][i] = CH(from + i);
        g_keep[slot][n + i] = g_at[from + i];
    }
}

void tcell_back(int slot, int top, int rows)
{
    u16 n, i;
    int r, c;

#ifdef RP_ZX_NEXT
    if (g_kpage != 0) {
        static u8 row_ch[ZX_COLS], row_at[ZX_COLS];
        u8 *k = KEEP_WINDOW + (slot ? 0x1000u : 0u);
        if (slot < 0 || slot > 1 || top < 0) return;
        if (rows > (int)keep_rows(slot)) rows = (int)keep_rows(slot);
        if (top + rows > ZX_ROWS) rows = ZX_ROWS - top;
        if (rows <= 0 || rows > (int)g_kused[slot]) return;
        n = (u16)rows * ZX_COLS;
        for (r = 0; r < rows; r++) {
            /* A row at a time, so interrupts are off only for a copy. */
            kpage_in();
            for (c = 0; c < ZX_COLS; c++) {
                row_ch[c] = k[CELL(r, c)];
                row_at[c] = k[n + CELL(r, c)];
            }
            kpage_out();
            for (c = 0; c < ZX_COLS; c++) tcell_put(top + r, c, row_ch[c], row_at[c]);
        }
        return;
    }
#endif
    if (slot < 0 || slot > 1 || top < 0 || g_keep[slot] == NULL) return;
    if (rows > (int)keep_rows(slot)) rows = (int)keep_rows(slot);
    if (top + rows > ZX_ROWS) rows = ZX_ROWS - top;
    if (rows <= 0 || g_keep_cap[slot] < (u16)(rows * ZX_COLS * 2u)) return;
    n = (u16)rows * ZX_COLS;
    i = 0;
    for (r = top; r < top + rows; r++) {
        for (c = 0; c < ZX_COLS; c++, i++) tcell_put(r, c, g_keep[slot][i], g_keep[slot][n + i]);
    }
}

void    tcell_frame_begin(void) {}
wp_bool tcell_frame_end(void) { return WP_FALSE; }

wp_bool tcell_zx_open(void)
{
    u16 i;
    int k, r;

    for (i = 0; i < (u16)(ZX_ROWS * ZX_COLS); i++) { CH(i) = ' '; g_at[i] = 0x07; }
#ifdef RP_ZX_NEXT
    WP_UNUSED(k);
    for (r = 0; r < ZX_ROWS; r++) {
        int c;
        for (c = 0; c < ZX_COLS; c++) draw_cell(r, c);
    }
    next_open();
#else
    for (r = 0; r < ZX_ROWS; r++) {
        for (k = 0; k < ZX_COLS / 2; k++) draw_pair(r, (u8)k);
    }
#endif
    /* The border black, as the screen's edge on a PC monitor. */
    outp(0xFE, 0);
    return WP_TRUE;
}

void tcell_zx_close(void)
{
    u16 i;

#ifdef RP_ZX_NEXT
    next_close();
#endif

    for (i = 0; i < 6144u; i++) *(u8 *)(0x4000u + i) = 0;
    for (i = 0; i < 768u; i++) *(u8 *)(0x5800u + i) = 0x38;   /* black ink, white paper */
    outp(0xFE, 7);
    for (i = 0; i < 2; i++) {
        if (g_keep[i] != NULL) { mem_free(g_keep[i]); g_keep[i] = NULL; g_keep_cap[i] = 0; }
    }
}

/* -- Keys ------------------------------------------------------------------

   The keyboard is read here as a matrix, not through the ROM's key
   decoding, which would turn Symbol Shift with a letter into a BASIC
   keyword. The Spectrum has no Ctrl, Alt or function keys, so:

     CAPS SHIFT + letter        capital letter
     CAPS SHIFT + 5 6 7 8       left, down, up, right
     CAPS SHIFT + 0             Backspace (DELETE)
     CAPS SHIFT + 9             Delete (GRAPHICS)
     CAPS SHIFT + 3 / 4         Page Up / Page Down (TRUE / INV. VIDEO)
     CAPS SHIFT + 1, or BREAK   Esc (EDIT; CAPS SHIFT + SPACE)
     CAPS SHIFT + 2             Caps Lock
     SYMBOL SHIFT + key         the symbol printed on it in red, where
                                that is one character; the BASIC words'
                                keys give what a PC has and the Spectrum
                                lacks: Y [  U ]  F {  G }  D \  S |  A ~
                                Q `  and SYMBOL SHIFT + SPACE is Tab
     EXTEND MODE (CAPS + SYMBOL SHIFT together), then:
         a letter               Ctrl + that letter
         a digit 1-9, 0         F1-F9, F10 (with CAPS SHIFT: Shift+F)
         an arrow               Ctrl + that arrow
     EXTEND MODE twice, then:
         a letter               Alt + that letter (the menus)
         a digit                Alt + F1-F10
         left / right           Home / End
         ENTER                  Alt alone

   A key held down repeats after half a second, then 16 times a second. */

static const u8 g_half_port[8] = { 0xFE, 0xFD, 0xFB, 0xF7, 0xEF, 0xDF, 0xBF, 0x7F };
/* Each half-row's five keys from bit 0. 0x01 CAPS SHIFT, 0x02 SYMBOL
   SHIFT, 0x0D ENTER. */
static const char g_keys[8][5] = {
    { 0x01, 'z', 'x', 'c', 'v' },
    { 'a', 's', 'd', 'f', 'g' },
    { 'q', 'w', 'e', 'r', 't' },
    { '1', '2', '3', '4', '5' },
    { '0', '9', '8', '7', '6' },
    { 'p', 'o', 'i', 'u', 'y' },
    { 0x0D, 'l', 'k', 'j', 'h' },
    { ' ', 0x02, 'm', 'n', 'b' }
};

/* SYMBOL SHIFT with each letter, 0 where nothing. */
static const char g_sym_letter[26] = {
    '~', '*', '?', '\\', 0,  '{', '}', '^', 0,  '-', '+', '=', '.',
    ',', ';', '"', '`',  '<', '|', '>', ']', '/', 0,  0,  '[', ':'
};
static const char g_sym_digit[10] = { '_', '!', '@', '#', '$', '%', '&', '\'', '(', ')' };

static u8  g_shift = 0;
static u32 g_codepoint = 0;
static wp_bool g_caps_lock = WP_FALSE;
static u8  g_prefix = 0;          /* EXTEND presses before the next key: 0, 1 or 2 */
static char g_held = 0;           /* the key last reported, 0 if none */
static u8  g_held_mods = 0;
static u32 g_next_repeat = 0;

#define MOD_CAPS 1
#define MOD_SYM  2

/* The one non-shift key down now (0 if none, or more than one) and the
   shifts with it. */
static char scan_matrix(u8 *mods)
{
    u8 r, b;
    char key = 0;
    u8 count = 0;

    *mods = 0;
    for (r = 0; r < 8; r++) {
        u8 bits = (u8)(~inp((u16)((u16)g_half_port[r] << 8 | 0xFE)) & 0x1F);
        for (b = 0; b < 5; b++) {
            char k;
            if (!(bits & (1u << b))) continue;
            k = g_keys[r][b];
            if (k == 0x01) { *mods |= MOD_CAPS; continue; }
            if (k == 0x02) { *mods |= MOD_SYM; continue; }
            key = k;
            count++;
        }
    }
    return count == 1 ? key : 0;
}

static u8 scan_of_char(char ch)
{
    static const char row_1[] = "1234567890-=";
    static const char row_q[] = "qwertyuiop[]";
    static const char row_a[] = "asdfghjkl;'`";
    static const char row_z[] = "\\zxcvbnm,./";
    /* The same keys shifted, as a PC keyboard has them. */
    static const char row_1s[] = "!@#$%^&*()_+";
    static const char row_qs[] = "QWERTYUIOP{}";
    static const char row_as[] = "ASDFGHJKL:\"~";
    static const char row_zs[] = "|ZXCVBNM<>?";
    u8 i;

    if (ch >= 'A' && ch <= 'Z') ch = (char)(ch + 'a' - 'A');
    if (ch == ' ') return 0x39;
    for (i = 0; row_1[i]; i++) if (row_1[i] == ch || row_1s[i] == ch) return (u8)(0x02 + i);
    for (i = 0; row_q[i]; i++) if (row_q[i] == ch || row_qs[i] == ch) return (u8)(0x10 + i);
    for (i = 0; row_a[i]; i++) if (row_a[i] == ch || row_as[i] == ch) return (u8)(0x1E + i);
    for (i = 0; row_z[i]; i++) if (row_z[i] == ch || row_zs[i] == ch) return (u8)(0x2B + i);
    return 0;
}

/* A new press, or a held key's repeat: WP_TRUE and the key. EXTEND
   (both shifts and nothing else) is reported as key 0x0E. */
static wp_bool poll_key(char *key, u8 *mods)
{
    char k = scan_matrix(mods);
    u32 now = zx_frames();

    if (k == 0 && *mods == (MOD_CAPS | MOD_SYM)) k = 0x0E;
    if (k == 0) { g_held = 0; return WP_FALSE; }
    /* A new key is a press; the shifts are those down with it, so letting
       go of CAPS SHIFT before the letter is not a second press. */
    if (k != g_held) {
        g_held = k;
        g_held_mods = *mods;
        g_next_repeat = now + 25;
        *key = k;
        return WP_TRUE;
    }
    if (k != 0x0E && (i32)(now - g_next_repeat) >= 0) {
        g_next_repeat = now + 3;
        *key = k;
        *mods = g_held_mods;
        return WP_TRUE;
    }
    return WP_FALSE;
}

static wp_bool g_pending = WP_FALSE;
static char g_pending_key;
static u8   g_pending_mods;

static void wait_frame(void)
{
#asm
    ei
    halt
#endasm
}

static void next_press(char *key, u8 *mods)
{
    if (g_pending) { g_pending = WP_FALSE; *key = g_pending_key; *mods = g_pending_mods; return; }
    while (!poll_key(key, mods)) wait_frame();
}

/* The key as the shell wants it. WP_FALSE for a key that means nothing
   (Caps Lock, an EXTEND press). */
static wp_bool translate(char k, u8 mods, u8 *ascii, u8 *scan)
{
    static const u8 caps_digit_scan[10] = {
        0x0E, 0x01, 0, 0x49, 0x51, 0x4B, 0x50, 0x48, 0x4D, 0x53
    };
    u8 prefix = g_prefix;

    *ascii = 0;
    *scan = 0;
    if (k == 0x0E) {
        g_prefix = (u8)(g_prefix < 2 ? g_prefix + 1 : 2);
        return WP_FALSE;
    }
    g_prefix = 0;

    if (k >= '0' && k <= '9' && !(mods & MOD_SYM)) {
        u8 d = (u8)(k - '0');
        u8 f = (u8)(d == 0 ? 9 : d - 1);              /* F1..F10 as 0..9 */

        if (mods & MOD_CAPS) {
            if (prefix != 0 && (d < 5 || d > 8)) {     /* Shift+F */
                *scan = (u8)(0x54 + f);
                g_shift = TCELL_SHIFT_LSHIFT;
                return WP_TRUE;
            }
            if (d == 2) { g_caps_lock = (wp_bool)!g_caps_lock; return WP_FALSE; }
            *scan = caps_digit_scan[d];
            if (*scan == 0x0E) *ascii = 8;
            if (*scan == 0x01) *ascii = 27;
            if (prefix == 1) {
                g_shift = TCELL_SHIFT_CTRL;            /* Ctrl + arrow */
            } else if (prefix == 2) {
                if (*scan == 0x4B) *scan = 0x47;       /* Home */
                else if (*scan == 0x4D) *scan = 0x4F;  /* End */
                else if (*scan == 0x48) *scan = 0x49;  /* Page Up */
                else if (*scan == 0x50) *scan = 0x51;  /* Page Down */
            }
            return WP_TRUE;
        }
        if (prefix == 1) { *scan = (u8)(0x3B + f); return WP_TRUE; }
        if (prefix == 2) { *scan = (u8)(0x68 + f); g_shift = TCELL_SHIFT_ALT; return WP_TRUE; }
    }
    if (k == ' ' && (mods & MOD_CAPS)) { *ascii = 27; *scan = 0x01; return WP_TRUE; }
    if (k == ' ' && (mods & MOD_SYM))  { *ascii = 9;  *scan = 0x0F; return WP_TRUE; }
    if (k == 0x0D) {
        if (prefix == 2) { g_shift = TCELL_SHIFT_ALT; return WP_TRUE; }   /* Alt alone */
        *ascii = 13; *scan = 0x1C;
        return WP_TRUE;
    }
    if (mods & MOD_SYM) {
        char c = 0;
        if (k >= 'a' && k <= 'z') c = g_sym_letter[k - 'a'];
        else if (k >= '0' && k <= '9') c = g_sym_digit[k - '0'];
        if (c == 0 && k == 'x') {                          /* the pound sign */
            g_codepoint = 0xA3;
            *scan = TCELL_SCAN_UNICODE;
            return WP_TRUE;
        }
        if (c == 0) return WP_FALSE;
        *ascii = (u8)c;
        *scan = scan_of_char(c);
        return WP_TRUE;
    }
    if (k >= 'a' && k <= 'z') {
        if (prefix == 1) { *ascii = (u8)(k - 'a' + 1); *scan = scan_of_char(k); g_shift = TCELL_SHIFT_CTRL; return WP_TRUE; }
        if (prefix == 2) { *scan = scan_of_char(k); g_shift = TCELL_SHIFT_ALT; return WP_TRUE; }
        *ascii = (u8)(((mods & MOD_CAPS) != 0) != (g_caps_lock != 0) ? k - 'a' + 'A' : k);
        *scan = scan_of_char(k);
        if (mods & MOD_CAPS) g_shift = TCELL_SHIFT_LSHIFT;
        return WP_TRUE;
    }
    *ascii = (u8)k;
    *scan = scan_of_char(k);
    return WP_TRUE;
}

void tcell_key(u8 *ascii, u8 *scan)
{
    char k;
    u8 mods;

    for (;;) {
        g_shift = 0;
        g_codepoint = 0;
        next_press(&k, &mods);
        if (translate(k, mods, ascii, scan)) return;
    }
}

u32 tcell_key_codepoint(void)
{
    return g_codepoint;
}

wp_bool tcell_key_waiting(void)
{
    if (g_pending) return WP_TRUE;
    if (poll_key(&g_pending_key, &g_pending_mods)) { g_pending = WP_TRUE; return WP_TRUE; }
    return WP_FALSE;
}

u8 tcell_shift(void)
{
    return g_shift;
}

/* Five frames, a tenth of a second, unless a key comes first. */
void tcell_idle(void)
{
    u8 i;

    for (i = 0; i < 5 && !g_pending; i++) {
        if (tcell_key_waiting()) return;
        wait_frame();
    }
}

/* No mouse: a Kempston mouse is not assumed. */
void tcell_mouse_open(void) {}
void tcell_mouse_show(wp_bool show) { WP_UNUSED(show); }
wp_bool tcell_mouse_pressed(int *col, int *row) { WP_UNUSED(col); WP_UNUSED(row); return WP_FALSE; }
wp_bool tcell_mouse_held(int *col, int *row) { WP_UNUSED(col); WP_UNUSED(row); return WP_FALSE; }
