/* SPDX-License-Identifier: LGPL-2.1-or-later */
#include <stdlib.h>
#include <qdos.h>
#include "platform.h"
#include "tcell.h"
#include "tcell_ql.h"
#include "font4x8.h"

/* The QL's screen as text cells.

   The screen is the QL's own, at 0x20000: 32 KB, 128 bytes a line, 256
   lines. In 8-colour mode (MODE 8, 256 x 256) each 16-bit word holds four
   pixels: its high byte G F G F G F G F and its low byte R B R B R B R B,
   pixel 0 in the top bits, F the flash bit (never set here). A colour is
   G R B, 0-7: black, blue, red, magenta, green, cyan, yellow, white --
   the PC's eight base colours in another order, so the PC colours the
   seam promises map one for one, without their bright halves.

   A cell is one word wide (4 pixels) and 10 lines high: the font's eight
   rows and two lines below, which the box-drawing characters fill from
   their last row so their lines meet the cell beneath. 25 rows use 250
   of the 256 lines.

   The QL's ROM font is not used: it has no box-drawing characters, and
   a program's dialogs are drawn with them. */

#define SCREEN ((volatile u16 *)0x20000L)
#define WORDS_PER_LINE 64
#define CELL_LINES 10

static u8 g_ch[QL_ROWS * QL_COLS];
static u8 g_at[QL_ROWS * QL_COLS];
static int g_cur_row = 0, g_cur_col = 0;
static wp_bool g_cur_on = WP_FALSE;
static chanid_t g_con = -1;
static short g_old_mode = 4, g_old_type = 0;
static wp_bool g_open = WP_FALSE;

/* PC colour (0-7) to QL colour. */
static const u8 g_pc_ql[8] = { 0, 1, 4, 5, 2, 3, 6, 7 };

/* The words for each 4-pixel pattern in the colours last drawn. */
static u16 g_tab[16];
static u8  g_tab_fg = 0xFF, g_tab_bg = 0xFF;

static void colours(u8 attr, u8 *fg, u8 *bg)
{
    u8 f = g_pc_ql[attr & 7], b = g_pc_ql[(attr >> 4) & 7];

    /* Two colours that differ only in brightness on a PC are one colour
       here: text is then drawn black on a light ground, white on a dark
       one, so it never vanishes. */
    if (f == b && (attr & 0x0F) != ((attr >> 4) & 0x0F)) f = (u8)((b & 4) ? 0 : 7);
    *fg = f;
    *bg = b;
}

static void set_tab(u8 fg, u8 bg)
{
    u8 n, i;

    if (fg == g_tab_fg && bg == g_tab_bg) return;
    for (n = 0; n < 16; n++) {
        u16 w = 0;
        for (i = 0; i < 4; i++) {
            u8 c = (n & (8 >> i)) ? fg : bg;
            u8 s = (u8)(6 - 2 * i);
            if (c & 4) w |= (u16)(0x200u << s);     /* green: high byte */
            if (c & 2) w |= (u16)(0x002u << s);     /* red: low byte */
            if (c & 1) w |= (u16)(0x001u << s);     /* blue */
        }
        g_tab[n] = w;
    }
    g_tab_fg = fg;
    g_tab_bg = bg;
}

static void draw_cell(int row, int col)
{
    int i = row * QL_COLS + col;
    u8 ch = g_ch[i], fg, bg, line, n = 0;
    volatile u16 *p = SCREEN + (long)row * CELL_LINES * WORDS_PER_LINE + col;
    const unsigned char *gl = zx_font4x8[ch];

    colours(g_at[i], &fg, &bg);
    if (g_cur_on && row == g_cur_row && col == g_cur_col) { u8 t = fg; fg = bg; bg = t; }
    set_tab(fg, bg);
    for (line = 0; line < 8; line++) {
        n = (u8)((line & 1) ? (gl[line >> 1] & 0x0F) : (gl[line >> 1] >> 4));
        *p = g_tab[n];
        p += WORDS_PER_LINE;
    }
    if (!(ch >= 0xB0 && ch <= 0xDF)) n = 0;
    *p = g_tab[n];
    p += WORDS_PER_LINE;
    *p = g_tab[n];
}

wp_bool tcell_ql_open(void)
{
    short mode = -1, type = -1;
    long i;
    int k;

    if (g_open) return WP_TRUE;
    mt_dmode(&mode, &type);                 /* -1, -1: just ask */
    g_old_mode = mode;
    g_old_type = type;
    mode = 8;
    type = -1;
    mt_dmode(&mode, &type);
    for (i = 0; i < 128L * 256L / 2L; i++) SCREEN[i] = 0;
    /* The keys come through a console channel; its window is never
       written to, and its cursor is turned on once, which gives it the
       keyboard, then off again so QDOS never flashes it over a cell. */
    g_con = io_open("con_16x10a496x246", 0);
    if (g_con < 0) {
        mode = g_old_mode; type = g_old_type;
        mt_dmode(&mode, &type);
        return WP_FALSE;
    }
    sd_cure(g_con, -1);
    sd_curs(g_con, -1);
    for (k = 0; k < QL_ROWS * QL_COLS; k++) { g_ch[k] = ' '; g_at[k] = 0x07; }
    g_tab_fg = g_tab_bg = 0xFF;
    g_cur_on = WP_TRUE;                 /* shown from the start (tcell.h) */
    g_open = WP_TRUE;
    return WP_TRUE;
}

void tcell_ql_close(void)
{
    short mode, type;

    if (!g_open) return;
    if (g_con >= 0) io_close(g_con);
    g_con = -1;
    mode = g_old_mode;
    type = g_old_type;
    mt_dmode(&mode, &type);
    g_open = WP_FALSE;
}

int tcell_cols(void) { return QL_COLS; }
int tcell_rows(void) { return QL_ROWS; }

void tcell_put(int row, int col, u8 ch, u8 attr)
{
    int i;

    if (row < 0 || row >= QL_ROWS || col < 0 || col >= QL_COLS) return;
    i = row * QL_COLS + col;
    if (g_ch[i] == ch && g_at[i] == attr) return;
    g_ch[i] = ch;
    g_at[i] = attr;
    draw_cell(row, col);
}

u8 tcell_attr(int row, int col)
{
    if (row < 0 || row >= QL_ROWS || col < 0 || col >= QL_COLS) return 0;
    return g_at[row * QL_COLS + col];
}

void tcell_set_attr(int row, int col, u8 attr)
{
    if (row < 0 || row >= QL_ROWS || col < 0 || col >= QL_COLS) return;
    tcell_put(row, col, g_ch[row * QL_COLS + col], attr);
}

/* The cursor is the cell with its colours swapped. */
void tcell_cursor(int row, int col)
{
    int r0 = g_cur_row, c0 = g_cur_col;

    if (row < 0 || row >= QL_ROWS || col < 0 || col >= QL_COLS) return;
    g_cur_row = row;
    g_cur_col = col;
    if (g_cur_on) {
        draw_cell(r0, c0);
        draw_cell(row, col);
    }
}

void tcell_cursor_show(wp_bool show)
{
    if ((show != 0) == (g_cur_on != 0)) return;
    g_cur_on = (wp_bool)(show != 0);
    draw_cell(g_cur_row, g_cur_col);
}

/* Saved screens: from the heap, rows of characters then attributes. */
static u8 *g_keep[2] = { NULL, NULL };
static int g_keep_rows[2] = { 0, 0 };

void tcell_keep(int slot, int top, int rows)
{
    long n;

    if (slot < 0 || slot > 1 || top < 0 || rows <= 0 || top + rows > QL_ROWS) return;
    n = (long)rows * QL_COLS;
    if (g_keep[slot] == NULL || g_keep_rows[slot] < rows) {
        if (g_keep[slot] != NULL) free(g_keep[slot]);
        g_keep[slot] = (u8 *)malloc((size_t)(2 * n));
        g_keep_rows[slot] = g_keep[slot] != NULL ? rows : 0;
        if (g_keep[slot] == NULL) return;
    }
    {
        long k;
        const u8 *c = g_ch + (long)top * QL_COLS, *a = g_at + (long)top * QL_COLS;
        for (k = 0; k < n; k++) { g_keep[slot][k] = c[k]; g_keep[slot][n + k] = a[k]; }
    }
}

void tcell_back(int slot, int top, int rows)
{
    long n, k;

    if (slot < 0 || slot > 1 || g_keep[slot] == NULL) return;
    if (top < 0 || rows <= 0 || top + rows > QL_ROWS || rows > g_keep_rows[slot]) return;
    n = (long)rows * QL_COLS;
    for (k = 0; k < n; k++)
        tcell_put(top + (int)(k / QL_COLS), (int)(k % QL_COLS), g_keep[slot][k], g_keep[slot][n + k]);
}

void tcell_frame_begin(void) {}
wp_bool tcell_frame_end(void) { return WP_FALSE; }

/* -- Keys -------------------------------------------------------------
   From the console channel, as QDOS gives them. The QL's own codes:
     0x0A ENTER, 0x1B ESC, 0x09 TAB, 0x01-0x1A CTRL with a letter
     0xC0 left, 0xC8 right, 0xD0 up, 0xD8 down; +1 ALT, +2 CTRL, +4 SHIFT
     0xE8 F1, 0xEC F2 ... 0xF8 F5; +1 CTRL, +2 SHIFT
     0xFF then a key: ALT with that key
     0x60 the pound sign, 0x7F copyright, 0x80-0xBF accented letters,
     Greek letters and arrows (the QL's character set)
   The QL keyboard has no Home, End, Page Up or Down, Backspace or Delete
   key; its software uses the arrows for them, and so does this:
     ALT+left / right    Home / End        SHIFT+up / down  Page Up / Down
     CTRL+left           Backspace         CTRL+right       Delete
     CTRL+SHIFT+left / right   Ctrl+Left / Right (a word)
     CTRL+SHIFT+up / down      Shift+Up / Down
     ALT+up / down       Ctrl+Home / End   SHIFT+left/right Shift+Left/Right
     SHIFT+F1-F5         F6-F10            CTRL+SHIFT+F1-F5 Shift+F1-F5
   An emulator's PC keys arrive as these (sQLux sends Backspace as
   CTRL+left, Home as ALT+left, and so on). */

static u8  g_shift = 0;
static u32 g_codepoint = 0;

/* QL characters 0x80-0xBF in Unicode; 0 where there is none. */
static const u16 g_ql_hi[64] = {
    0x00E4, 0x00E3, 0x00E5, 0x00E9, 0x00F6, 0x00F5, 0x00F8, 0x00FC,
    0x00E7, 0x00F1, 0x00E6, 0x0153, 0x00E1, 0x00E0, 0x00E2, 0x00EB,
    0x00E8, 0x00EA, 0x00EF, 0x00ED, 0x00EC, 0x00EE, 0x00F3, 0x00F2,
    0x00F4, 0x00FA, 0x00F9, 0x00FB, 0x00DF, 0x00A2, 0x00A5, 0x0060,
    0x00C4, 0x00C3, 0x00C5, 0x00C9, 0x00D6, 0x00D5, 0x00D8, 0x00DC,
    0x00C7, 0x00D1, 0x00C6, 0x0152, 0x03B1, 0x03B4, 0x03B8, 0x03BB,
    0x03BC, 0x03C0, 0x03C6, 0x00A1, 0x00BF, 0,      0x00A7, 0x00A4,
    0x00AB, 0x00BB, 0x00B0, 0x00F7, 0x2190, 0x2192, 0x2191, 0x2193
};

static u8 scan_of_char(char ch)
{
    static const char row_1[] = "1234567890-=";
    static const char row_q[] = "qwertyuiop[]";
    static const char row_a[] = "asdfghjkl;'`";
    static const char row_z[] = "\\zxcvbnm,./";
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

static void arrow(u8 c, u8 *ascii, u8 *scan)
{
    /* [direction][QL modifiers 0-7]: scan, then shift state. */
    static const u8 tab[4][8][2] = {
        /* left */  { {0x4B,0}, {0x47,0}, {0x0E,0}, {0x47,TCELL_SHIFT_CTRL},
                      {0x4B,TCELL_SHIFT_LSHIFT}, {0x47,TCELL_SHIFT_LSHIFT}, {0x4B,TCELL_SHIFT_CTRL}, {0x47,TCELL_SHIFT_CTRL} },
        /* right */ { {0x4D,0}, {0x4F,0}, {0x53,0}, {0x4F,TCELL_SHIFT_CTRL},
                      {0x4D,TCELL_SHIFT_LSHIFT}, {0x4F,TCELL_SHIFT_LSHIFT}, {0x4D,TCELL_SHIFT_CTRL}, {0x4F,TCELL_SHIFT_CTRL} },
        /* up */    { {0x48,0}, {0x47,TCELL_SHIFT_CTRL}, {0x48,TCELL_SHIFT_CTRL}, {0x47,TCELL_SHIFT_CTRL},
                      {0x49,0}, {0x49,TCELL_SHIFT_CTRL}, {0x48,TCELL_SHIFT_LSHIFT}, {0x49,TCELL_SHIFT_CTRL} },
        /* down */  { {0x50,0}, {0x4F,TCELL_SHIFT_CTRL}, {0x50,TCELL_SHIFT_CTRL}, {0x4F,TCELL_SHIFT_CTRL},
                      {0x51,0}, {0x51,TCELL_SHIFT_CTRL}, {0x50,TCELL_SHIFT_LSHIFT}, {0x51,TCELL_SHIFT_CTRL} }
    };
    u8 d = (u8)((c - 0xC0) >> 3), m = (u8)(c & 7);

    *scan = tab[d][m][0];
    g_shift = tab[d][m][1];
    if (*scan == 0x0E) *ascii = 8;              /* Backspace */
}

static wp_bool next_byte(u8 *b, timeout_t t)
{
    char c;

    if (g_con < 0) return WP_FALSE;
    if (io_fbyte(g_con, t, &c) < 0) return WP_FALSE;
    *b = (u8)c;
    return WP_TRUE;
}

static wp_bool translate(u8 c, u8 *ascii, u8 *scan)
{
    *ascii = 0;
    *scan = 0;
    if (c == 0xFF) {                            /* ALT with the next key */
        u8 k;
        if (!next_byte(&k, -1)) return WP_FALSE;
        if (k == 0x0A) { g_shift = TCELL_SHIFT_ALT; return WP_TRUE; }   /* ALT alone */
        if (k >= 0xE8 && k <= 0xFB) {
            *scan = (u8)(0x68 + ((k - 0xE8) >> 2));
            g_shift = TCELL_SHIFT_ALT;
            return WP_TRUE;
        }
        if (k >= 0x20 && k < 0x7F) {
            *scan = scan_of_char((char)k);
            g_shift = TCELL_SHIFT_ALT;
            return WP_TRUE;
        }
        return WP_FALSE;
    }
    if (c == 0x0A) { *ascii = 13; *scan = 0x1C; return WP_TRUE; }
    if (c == 0x1B) { *ascii = 27; *scan = 0x01; return WP_TRUE; }
    if (c == 0x09) { *ascii = 9;  *scan = 0x0F; return WP_TRUE; }
    if (c == 0xFD) { *scan = 0x0F; g_shift = TCELL_SHIFT_LSHIFT; return WP_TRUE; }   /* SHIFT+TAB */
    if (c >= 0x01 && c <= 0x1A) {
        *ascii = c;
        *scan = scan_of_char((char)('a' + c - 1));
        g_shift = TCELL_SHIFT_CTRL;
        return WP_TRUE;
    }
    if (c >= 0xC0 && c <= 0xDF) { arrow(c, ascii, scan); return WP_TRUE; }
    if (c >= 0xE8 && c <= 0xFB) {
        u8 f = (u8)((c - 0xE8) >> 2), m = (u8)((c - 0xE8) & 3);
        if (m == 0) *scan = (u8)(0x3B + f);
        else if (m == 1) { *scan = (u8)(0x5E + f); g_shift = TCELL_SHIFT_CTRL; }
        else if (m == 2) *scan = (u8)(0x40 + f);        /* F6-F10 */
        else { *scan = (u8)(0x54 + f); g_shift = TCELL_SHIFT_LSHIFT; }
        return WP_TRUE;
    }
    if (c == 0x60 || c == 0x7F || (c >= 0x80 && c <= 0xBF)) {
        g_codepoint = c == 0x60 ? 0xA3 : c == 0x7F ? 0xA9 : g_ql_hi[c - 0x80];
        if (g_codepoint == 0) return WP_FALSE;
        *scan = TCELL_SCAN_UNICODE;
        return WP_TRUE;
    }
    if (c >= 0x20 && c < 0x7F) {
        *ascii = c;
        *scan = scan_of_char((char)c);
        if (c >= 'A' && c <= 'Z') g_shift = TCELL_SHIFT_LSHIFT;
        return WP_TRUE;
    }
    return WP_FALSE;
}

static wp_bool g_pending = WP_FALSE;
static u8 g_pending_byte;

void tcell_key(u8 *ascii, u8 *scan)
{
    u8 c;

    for (;;) {
        g_shift = 0;
        g_codepoint = 0;
        if (g_pending) { c = g_pending_byte; g_pending = WP_FALSE; }
        else if (!next_byte(&c, -1)) continue;
        if (translate(c, ascii, scan)) return;
    }
}

u32 tcell_key_codepoint(void)
{
    return g_codepoint;
}

wp_bool tcell_key_waiting(void)
{
    if (g_pending) return WP_TRUE;
    if (next_byte(&g_pending_byte, 0)) { g_pending = WP_TRUE; return WP_TRUE; }
    return WP_FALSE;
}

u8 tcell_shift(void)
{
    return g_shift;
}

/* A tenth of a second, unless a key comes first. */
void tcell_idle(void)
{
    if (g_pending || g_con < 0) return;
    if (next_byte(&g_pending_byte, 5)) g_pending = WP_TRUE;
}

/* No mouse: a QIMI or SuperMouse is not assumed. */
void tcell_mouse_open(void) {}
void tcell_mouse_show(wp_bool show) { WP_UNUSED(show); }
wp_bool tcell_mouse_pressed(int *col, int *row) { WP_UNUSED(col); WP_UNUSED(row); return WP_FALSE; }
wp_bool tcell_mouse_held(int *col, int *row) { WP_UNUSED(col); WP_UNUSED(row); return WP_FALSE; }
