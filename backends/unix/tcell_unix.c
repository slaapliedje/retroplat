/* SPDX-License-Identifier: LGPL-2.1-or-later */
#include <sys/types.h>
#include <stdlib.h>
#include <string.h>
#include <poll.h>
#ifdef RP_CURSES_WIDE
#include <locale.h>
#endif
#include <curses.h>
#include "platform.h"
#include "utf8.h"
#include "tcell_unix.h"

/* The text-cell screen (tcell.h) on a Unix terminal, through curses: the
   cells are kept here and written to curses when the shell next waits
   for a key, so a repaint costs the terminal only what changed. SVR4.0's
   curses (AMIX, Atari System V) and ncurses both serve.

   What the terminal can show is decided once, at the start, from the
   locale (LC_ALL, LC_CTYPE, LANG) unless RETROWP_CHARSET says
   ("ascii", "latin1", "utf8"): UTF-8 shows everything a font of the
   terminal has; Latin-1 its 256; plain ASCII the nearest plain letter,
   or '?'. Box drawing goes by curses's line characters (ACS_*) where
   UTF-8 is not there, which every terminal curses knows can draw. */

#define MAX_COLS 255
#define MAX_ROWS 100

typedef struct {
    u32 cp;
    u8  attr;
} cell;

enum { OUT_ASCII, OUT_LATIN1, OUT_UTF8 };

static cell *g_cells;        /* rows x cols */
static cell *g_shown;        /* what curses has been given */
static cell *g_keep[2];      /* tcell_keep's slots */
static int   g_cols = 80, g_rows = 24;
static int   g_out = OUT_ASCII;
static wp_bool g_color = WP_FALSE;
static wp_bool g_color16 = WP_FALSE;  /* the bright eight as colours of their own */
static int   g_cur_row, g_cur_col;
static wp_bool g_cur_hidden = WP_FALSE;
static u8    g_shift;        /* what came with the key just read */
static u32   g_codepoint;
static int   g_pending = -1; /* a key read ahead, or -1 */

/* -- Sizes and buffers ------------------------------------------------ */

static void read_size(void)
{
    g_cols = COLS < 1 ? 1 : (COLS > MAX_COLS ? MAX_COLS : COLS);
    g_rows = LINES < 1 ? 1 : (LINES > MAX_ROWS ? MAX_ROWS : LINES);
}

static void cells_blank(cell *c, u32 n)
{
    u32 i;
    for (i = 0; i < n; i++) { c[i].cp = ' '; c[i].attr = 0x07; }
}

static void buffers_free(void)
{
    mem_free(g_cells); mem_free(g_shown); mem_free(g_keep[0]); mem_free(g_keep[1]);
    g_cells = g_shown = g_keep[0] = g_keep[1] = NULL;
}

static wp_bool buffers_alloc(void)
{
    u32 n = (u32)g_cols * (u32)g_rows, k = (u32)g_cols * TCELL_KEEP_ROWS;

    buffers_free();
    g_cells = (cell *)mem_alloc(n * (u32)sizeof(cell));
    g_shown = (cell *)mem_alloc(n * (u32)sizeof(cell));
    g_keep[0] = (cell *)mem_alloc(n * (u32)sizeof(cell));
    g_keep[1] = (cell *)mem_alloc(k * (u32)sizeof(cell));
    if (g_cells == NULL || g_shown == NULL || g_keep[0] == NULL || g_keep[1] == NULL) {
        buffers_free();
        return WP_FALSE;
    }
    cells_blank(g_cells, n);
    cells_blank(g_keep[0], n);
    cells_blank(g_keep[1], k);
    memset(g_shown, 0xFF, (size_t)n * sizeof(cell));   /* nothing shown yet */
    return WP_TRUE;
}

int tcell_cols(void) { return g_cols; }
int tcell_rows(void) { return g_rows; }

static cell *at(int row, int col)
{
    if (g_cells == NULL || row < 0 || row >= g_rows || col < 0 || col >= g_cols) return NULL;
    return &g_cells[row * g_cols + col];
}

/* -- Cells ------------------------------------------------------------- */

void tcell_unix_put_cp(int row, int col, u32 cp, u8 attr)
{
    cell *c = at(row, col);
    if (c != NULL) { c->cp = cp; c->attr = attr; }
}

void tcell_put(int row, int col, u8 ch, u8 attr)
{
    tcell_unix_put_cp(row, col, ch < 0x80 ? (u32)ch : (u32)tcell_cp437_hi[ch - 0x80], attr);
}

u8 tcell_attr(int row, int col)
{
    cell *c = at(row, col);
    return c != NULL ? c->attr : 0;
}

void tcell_set_attr(int row, int col, u8 attr)
{
    cell *c = at(row, col);
    if (c != NULL) c->attr = attr;
}

void tcell_cursor(int row, int col)
{
    g_cur_row = row;
    g_cur_col = col;
}

void tcell_cursor_show(wp_bool show)
{
    g_cur_hidden = (wp_bool)!show;
}

void tcell_keep(int slot, int top, int rows)
{
    if (slot == 0) {
        if (g_cells != NULL) memcpy(g_keep[0], g_cells, (size_t)g_cols * (size_t)g_rows * sizeof(cell));
        return;
    }
    if (g_cells == NULL || top < 0 || rows <= 0 || rows > TCELL_KEEP_ROWS || top + rows > g_rows) return;
    memcpy(g_keep[1], &g_cells[top * g_cols], (size_t)rows * (size_t)g_cols * sizeof(cell));
}

void tcell_back(int slot, int top, int rows)
{
    if (slot == 0) {
        if (g_cells != NULL) memcpy(g_cells, g_keep[0], (size_t)g_cols * (size_t)g_rows * sizeof(cell));
        return;
    }
    if (g_cells == NULL || top < 0 || rows <= 0 || rows > TCELL_KEEP_ROWS || top + rows > g_rows) return;
    memcpy(&g_cells[top * g_cols], g_keep[1], (size_t)rows * (size_t)g_cols * sizeof(cell));
}

void tcell_frame_begin(void) {}
wp_bool tcell_frame_end(void) { return WP_FALSE; }

wp_bool tcell_unix_wide_ok(void)
{
    return (wp_bool)(g_out == OUT_UTF8);
}

/* -- Onto the terminal --------------------------------------------------- */

/* PC colour numbers to curses's: black blue green cyan red magenta
   brown grey. */
static const short k_pc_to_curses[8] = {
    COLOR_BLACK, COLOR_BLUE, COLOR_GREEN, COLOR_CYAN,
    COLOR_RED, COLOR_MAGENTA, COLOR_YELLOW, COLOR_WHITE
};

static chtype attr_of(u8 a)
{
    u8 fg = (u8)(a & 0x0F), bg = (u8)((a >> 4) & 0x07);
    chtype out = (fg & 0x08) ? A_BOLD : 0;

    if (g_color16) return COLOR_PAIR(1 + bg * 16 + fg);
    if (g_color) {
        /* Bright on its own colour (the menus' letters, bright white on
           grey): bold does not brighten every terminal's colours, and the
           letter would vanish -- black and underlined instead. */
        if ((fg & 0x08) && (fg & 7) == bg) return A_UNDERLINE | COLOR_PAIR(bg * 8);
        return out | COLOR_PAIR(bg * 8 + (fg & 7));
    }
    /* No colour: any background is the inverse, as the title bar and a
       selection are; a light text is bold. */
    if (bg != 0) out |= A_REVERSE;
    return out;
}

/* A box-drawing or block character, as curses's line drawing. */
static chtype acs_of(u32 cp)
{
    switch (cp) {
    case 0x2500: case 0x2550: return ACS_HLINE;
    case 0x2502: case 0x2551: return ACS_VLINE;
    case 0x250C: case 0x2554: case 0x2552: case 0x2553: return ACS_ULCORNER;
    case 0x2510: case 0x2557: case 0x2555: case 0x2556: return ACS_URCORNER;
    case 0x2514: case 0x255A: case 0x2558: case 0x2559: return ACS_LLCORNER;
    case 0x2518: case 0x255D: case 0x255B: case 0x255C: return ACS_LRCORNER;
    case 0x251C: case 0x2560: case 0x255E: case 0x255F: return ACS_LTEE;
    case 0x2524: case 0x2563: case 0x2561: case 0x2562: return ACS_RTEE;
    case 0x252C: case 0x2566: case 0x2564: case 0x2565: return ACS_TTEE;
    case 0x2534: case 0x2569: case 0x2567: case 0x2568: return ACS_BTEE;
    case 0x253C: case 0x256C: case 0x256A: case 0x256B: return ACS_PLUS;
    case 0x2591: case 0x2592: case 0x2593: return ACS_CKBOARD;
    case 0x2588: case 0x2584: case 0x2580: case 0x258C: case 0x2590: case 0x25A0: return ACS_BLOCK;
    default: return 0;
    }
}

static void show_cell(int row, int col, const cell *c)
{
    chtype a = attr_of(c->attr);
    u32 cp = c->cp;

    move(row, col);
    if (cp < 0x80) {
        addch((chtype)(cp < 0x20 ? '?' : cp) | a);
        return;
    }
    if (g_out == OUT_UTF8) {
        char buf[8];
        u32 n = utf8_encode(cp, (u8 *)buf);
        buf[n] = '\0';
        attrset(a);
        addstr(buf);
        attrset(A_NORMAL);
        return;
    }
    {
        chtype acs = acs_of(cp);
        if (acs != 0) { addch(acs | a); return; }
    }
    if (g_out == OUT_LATIN1 && cp >= 0xA0 && cp <= 0xFF) {
        addch((chtype)cp | a);
        return;
    }
    {
        u8 f = utf8_ascii_fallback(cp);
        addch((chtype)(f != 0 ? f : '?') | a);
    }
}

static void flush(void)
{
    int r, c;

    if (g_cells == NULL) return;
    for (r = 0; r < g_rows; r++) {
        for (c = 0; c < g_cols; c++) {
            cell *now = &g_cells[r * g_cols + c], *was = &g_shown[r * g_cols + c];
            if (now->cp == was->cp && now->attr == was->attr) continue;
            *was = *now;
            if (now->cp == TCELL_WIDE_NEXT) continue;      /* drawn with the cell before */
            /* The last cell of the screen: writing it scrolls some
               terminals, so it is left. */
            if (r == g_rows - 1 && c == g_cols - 1) continue;
            show_cell(r, c, now);
        }
    }
    if (g_cur_hidden || g_cur_row < 0 || g_cur_row >= g_rows || g_cur_col < 0 || g_cur_col >= g_cols) {
        curs_set(0);
    } else {
        curs_set(1);
        move(g_cur_row, g_cur_col);
    }
    refresh();
}

/* -- Opening and closing (tcell_unix.h) ------------------------------- */

static int charset_from_env(void)
{
    const char *v = getenv("RETROWP_CHARSET");
    const char *names[3];
    int i;

    if (v != NULL) {
        if (strcmp(v, "utf8") == 0) return OUT_UTF8;
        if (strcmp(v, "latin1") == 0) return OUT_LATIN1;
        return OUT_ASCII;
    }
    names[0] = getenv("LC_ALL"); names[1] = getenv("LC_CTYPE"); names[2] = getenv("LANG");
    for (i = 0; i < 3; i++) {
        if (names[i] == NULL || names[i][0] == '\0') continue;
        if (strstr(names[i], "UTF-8") != NULL || strstr(names[i], "utf8") != NULL || strstr(names[i], "UTF8") != NULL)
            return OUT_UTF8;
        if (strstr(names[i], "8859") != NULL) return OUT_LATIN1;
        return OUT_ASCII;
    }
    return OUT_ASCII;
}

wp_bool tcell_unix_open(void)
{
    g_out = charset_from_env();
#ifdef RP_CURSES_WIDE
    (void)setlocale(LC_CTYPE, "");               /* ncursesw writes UTF-8 by the locale */
#else
    if (g_out == OUT_UTF8) g_out = OUT_LATIN1;   /* this curses writes bytes, not characters */
#endif
    initscr();
    raw();
    noecho();
    nonl();
    keypad(stdscr, TRUE);
#ifdef NCURSES_VERSION
    /* ncurses waits a second after Esc for the rest of a sequence; the
       sequences it misses are decoded here (decode_sequence), and Esc
       alone answers at once. */
    (void)set_escdelay(60);
#endif
    intrflush(stdscr, FALSE);
    meta(stdscr, TRUE);
    if (has_colors() && start_color() != ERR && COLORS >= 16 && COLOR_PAIRS >= 129) {
        short f, b;
        for (b = 0; b < 8; b++) {
            for (f = 0; f < 16; f++) {
                short cf = (short)(k_pc_to_curses[f & 7] + ((f & 8) ? 8 : 0));
                init_pair((short)(1 + b * 16 + f), cf, k_pc_to_curses[b]);
            }
        }
        g_color = g_color16 = WP_TRUE;
    } else if (has_colors() && start_color() != ERR && COLOR_PAIRS >= 64) {
        short f, b;
        for (b = 0; b < 8; b++) {
            for (f = 0; f < 8; f++) {
                if (b * 8 + f != 0) init_pair((short)(b * 8 + f), k_pc_to_curses[f], k_pc_to_curses[b]);
            }
        }
        g_color = WP_TRUE;
    }
    read_size();
    return buffers_alloc();
}

void tcell_unix_close(void)
{
    if (g_cells != NULL) {
        cells_blank(g_cells, (u32)g_cols * (u32)g_rows);
        flush();
    }
    curs_set(1);
    endwin();
    buffers_free();
}

/* -- Keys ----------------------------------------------------------------- */

/* The set 1 scan code of a letter, digit or symbol key, for a character
   typed on it (the shell's Alt+letter menus go by these). */
static u8 scan_of_char(int ch)
{
    static const char row_1[] = "1234567890-=";
    static const char row_q[] = "qwertyuiop[]";
    static const char row_a[] = "asdfghjkl;'`";
    static const char row_z[] = "\\zxcvbnm,./";
    const char *p;

    if (ch >= 'A' && ch <= 'Z') ch += 'a' - 'A';
    if (ch == ' ') return 0x39;
    if ((p = strchr(row_1, ch)) != NULL && ch != 0) return (u8)(0x02 + (p - row_1));
    if ((p = strchr(row_q, ch)) != NULL && ch != 0) return (u8)(0x10 + (p - row_q));
    if ((p = strchr(row_a, ch)) != NULL && ch != 0) return (u8)(0x1E + (p - row_a));
    if ((p = strchr(row_z, ch)) != NULL && ch != 0) return (u8)(0x2B + (p - row_z));
    return 0;
}

static int next_key(int wait_ms)
{
    int ch;

    if (g_pending >= 0) { ch = g_pending; g_pending = -1; return ch; }
    timeout(wait_ms);
    ch = getch();
    timeout(-1);
    return ch;
}

/* The rest of a UTF-8 character whose first byte is b. */
static u32 utf8_rest(int b)
{
    u8 buf[4];
    u32 need = (b >= 0xF0) ? 4u : (b >= 0xE0) ? 3u : 2u, n = 1, cp = 0;

    buf[0] = (u8)b;
    while (n < need) {
        int c = next_key(50);
        if (c == ERR || (c & 0xC0) != 0x80) { if (c != ERR) g_pending = c; return '?'; }
        buf[n++] = (u8)c;
    }
    return utf8_decode(buf, n, &cp) == n ? cp : (u32)'?';
}

/* F1-F10 with Shift, Ctrl or Alt: the PC's own code for each chord
   (Shift+F1 0x54, Ctrl+F1 0x5E, Alt+F1 0x68), and the shift state. */
static void fkey_chord(u8 *scan, u8 shift)
{
    if (*scan < 0x3B || *scan > 0x44) return;
    if (shift & TCELL_SHIFT_ALT) *scan = (u8)(*scan + 0x2D);
    else if (shift & TCELL_SHIFT_CTRL) *scan = (u8)(*scan + 0x23);
    else if (shift & TCELL_SHIFT_LSHIFT) *scan = (u8)(*scan + 0x19);
    g_shift = shift;
}

/* A terminal's own sequence that its terminfo entry does not list (a
   VT100's has no F5-F10, and xterm sends them anyway): ESC [ or ESC O,
   then parameters, then a final letter or '~'. The common ones are the
   PC keys they name; the rest are dropped. WP_TRUE when it was one. */
static wp_bool decode_sequence(int intro, u8 *scan)
{
    static const u8 tilde[25] = {
        0, 0x47, 0x52, 0x53, 0x4F, 0x49, 0x51, 0x47, 0x4F, 0, 0,      /* 1-8 */
        0x3B, 0x3C, 0x3D, 0x3E, 0x3F, 0, 0x40, 0x41, 0x42, 0x43, 0x44, /* 11-21 F1-F10 */
        0, 0x85, 0x86                                                  /* 23-24 F11-F12 */
    };
    int n = 0, c, mod = 0, have_mod = 0;

    for (;;) {
        c = next_key(60);
        if (c == ERR) return WP_FALSE;
        if (c >= '0' && c <= '9') { if (have_mod) mod = mod * 10 + (c - '0'); else n = n * 10 + (c - '0'); continue; }
        if (c == ';') { have_mod = 1; continue; }
        break;
    }
    /* xterm's modifier parameter, one more than its bits: 1 Shift,
       2 Alt, 4 Ctrl. */
    if (mod > 1) {
        mod -= 1;
        g_shift = (u8)(((mod & 1) ? TCELL_SHIFT_LSHIFT : 0) |
                       ((mod & 2) ? TCELL_SHIFT_ALT : 0) |
                       ((mod & 4) ? TCELL_SHIFT_CTRL : 0));
    }
    switch (c) {
    case 'A': *scan = 0x48; return WP_TRUE;
    case 'B': *scan = 0x50; return WP_TRUE;
    case 'C': *scan = 0x4D; return WP_TRUE;
    case 'D': *scan = 0x4B; return WP_TRUE;
    case 'H': *scan = 0x47; return WP_TRUE;
    case 'F': *scan = 0x4F; return WP_TRUE;
    case 'Z': *scan = 0x0F; g_shift = TCELL_SHIFT_LSHIFT; return WP_TRUE;
    case 'P': case 'Q': case 'R': case 'S':           /* PF1-PF4: F1-F4 */
        *scan = (u8)(0x3B + (c - 'P'));
        fkey_chord(scan, g_shift);
        return WP_TRUE;
    case '~':
        if (intro == '[' && n > 0 && n < 25 && tilde[n] != 0) {
            *scan = tilde[n];
            fkey_chord(scan, g_shift);
            return WP_TRUE;
        }
        return WP_TRUE;                                 /* one this shell has no use for */
    default:
        return WP_TRUE;
    }
}

void tcell_key(u8 *ascii, u8 *scan)
{
    int ch;

    flush();
    g_shift = 0;
    g_codepoint = 0;
    *ascii = 0;
    *scan = 0;
    for (;;) {
        ch = next_key(-1);
        if (ch != ERR) break;
    }
    switch (ch) {
    case KEY_UP:        *scan = 0x48; return;
    case KEY_DOWN:      *scan = 0x50; return;
    case KEY_LEFT:      *scan = 0x4B; return;
    case KEY_RIGHT:     *scan = 0x4D; return;
    case KEY_SLEFT:     *scan = 0x4B; g_shift = TCELL_SHIFT_LSHIFT; return;
    case KEY_SRIGHT:    *scan = 0x4D; g_shift = TCELL_SHIFT_LSHIFT; return;
    case KEY_SR:        *scan = 0x48; g_shift = TCELL_SHIFT_LSHIFT; return;
    case KEY_SF:        *scan = 0x50; g_shift = TCELL_SHIFT_LSHIFT; return;
    case KEY_HOME:      *scan = 0x47; return;
    case KEY_END:       *scan = 0x4F; return;
    case KEY_PPAGE:     *scan = 0x49; return;
    case KEY_NPAGE:     *scan = 0x51; return;
    case KEY_DC:        *scan = 0x53; return;
    case KEY_IC:        *scan = 0x52; return;
    case KEY_BTAB:      *scan = 0x0F; g_shift = TCELL_SHIFT_LSHIFT; return;
    case KEY_BACKSPACE: case 127: case 8: *ascii = 8; *scan = 0x0E; return;
    case KEY_ENTER: case 13: case 10: *ascii = 13; *scan = 0x1C; return;
    case 9:             *ascii = 9; *scan = 0x0F; return;
#ifdef KEY_RESIZE
    case KEY_RESIZE:
        read_size();
        (void)buffers_alloc();
        clear();
        *scan = TCELL_SCAN_RESIZE;
        return;
#endif
    default: break;
    }
    if (ch >= KEY_F0 + 1 && ch <= KEY_F0 + 10) { *scan = (u8)(0x3B + (ch - KEY_F0 - 1)); return; }
    /* Shift+F1..F10, as xterm and its kin send them: the PC's own codes
       (the shell prints on Shift+F7, as WordPerfect did). */
    if (ch >= KEY_F0 + 13 && ch <= KEY_F0 + 22) {
        *scan = (u8)(0x54 + (ch - KEY_F0 - 13));
        g_shift = TCELL_SHIFT_LSHIFT;
        return;
    }
    /* Ctrl and Alt with them, as xterm's terminfo numbers them
       (F25-F34, F49-F58): WordPerfect's Ctrl+F4 Move and Alt+F4 Block. */
    if (ch >= KEY_F0 + 25 && ch <= KEY_F0 + 34) {
        *scan = (u8)(0x3B + (ch - KEY_F0 - 25));
        fkey_chord(scan, TCELL_SHIFT_CTRL);
        return;
    }
    if (ch >= KEY_F0 + 49 && ch <= KEY_F0 + 58) {
        *scan = (u8)(0x3B + (ch - KEY_F0 - 49));
        fkey_chord(scan, TCELL_SHIFT_ALT);
        return;
    }
    if (ch == KEY_F0 + 11) { *scan = 0x85; return; }
    if (ch == KEY_F0 + 12) { *scan = 0x86; return; }
    if (ch == 27) {
        /* Esc alone, or the Meta prefix a terminal sends for Alt+key. */
        int c2 = next_key(60);
        if (c2 == ERR) { *ascii = 27; *scan = 0x01; return; }
        if (c2 == '[' || c2 == 'O') {
            if (!decode_sequence(c2, scan)) { *ascii = 27; *scan = 0x01; }
            return;
        }
        /* Esc before a key's own sequence: Alt with that key, from a
           terminal that sends Alt as Esc. */
        if (c2 == 27) {
            int c3 = next_key(60);
            if (c3 == '[' || c3 == 'O') {
                if (decode_sequence(c3, scan)) {
                    u8 f = *scan;
                    if (f >= 0x3B && f <= 0x44) fkey_chord(scan, TCELL_SHIFT_ALT);
                    else g_shift |= TCELL_SHIFT_ALT;
                    return;
                }
            } else if (c3 != ERR) {
                g_pending = c3;
            }
            *ascii = 27;                      /* Esc twice: one now, the other next if nothing came after */
            *scan = 0x01;
            if (g_pending < 0) g_pending = 27;
            return;
        }
        if (c2 >= 0x20 && c2 < 0x7F && scan_of_char(c2) != 0) {
            g_shift = TCELL_SHIFT_ALT;
            *scan = scan_of_char(c2);
            return;
        }
        g_pending = c2;
        *ascii = 27;
        *scan = 0x01;
        return;
    }
    if (ch >= 0x100) return;                 /* a key this shell has no use for */
    if (ch < 0x20) {                          /* Ctrl+letter */
        *ascii = (u8)ch;
        *scan = scan_of_char(ch + 'a' - 1);
        return;
    }
    if (ch >= 0x80 && g_out == OUT_UTF8 && ch >= 0xC0) {
        u32 cp = utf8_rest(ch);
        if (cp <= 0xFF) { *ascii = (u8)cp; return; }
        g_codepoint = cp;
        *scan = TCELL_SCAN_UNICODE;
        return;
    }
    *ascii = (u8)ch;                          /* ASCII, or a Latin-1 byte */
    *scan = scan_of_char(ch);
}

u32 tcell_key_codepoint(void)
{
    return g_codepoint;
}

wp_bool tcell_key_waiting(void)
{
    int ch;

    g_shift = 0;
    if (g_pending >= 0) return WP_TRUE;
    flush();
    ch = next_key(0);
    if (ch == ERR) return WP_FALSE;
    g_pending = ch;
    return WP_TRUE;
}

u8 tcell_shift(void)
{
    return g_shift;
}

/* Up to a tenth of a second waiting for the terminal: autosave and the
   rest of the shell's idle work run between. */
void tcell_idle(void)
{
    struct pollfd p;

    g_shift = 0;
    if (g_pending >= 0) return;
    p.fd = 0;
    p.events = POLLIN;
    p.revents = 0;
    (void)poll(&p, 1, 100);
}

/* No mouse on a terminal here. */
void tcell_mouse_open(void) {}
void tcell_mouse_show(wp_bool show) { WP_UNUSED(show); }
wp_bool tcell_mouse_pressed(int *col, int *row) { WP_UNUSED(col); WP_UNUSED(row); return WP_FALSE; }
wp_bool tcell_mouse_held(int *col, int *row) { WP_UNUSED(col); WP_UNUSED(row); return WP_FALSE; }
