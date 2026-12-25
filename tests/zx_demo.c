/* SPDX-License-Identifier: LGPL-2.1-or-later */
/* The Spectrum backend's demonstration and smoke test (tools/zx/ci_zx.sh).

   It draws a screen through the text-cell seam and platform.h -- a
   title bar, a double-lined box, the font, the colours and a status
   line -- then runs the clipboard checks of tests/conformance.c (and the
   file checks too when built with ZX_FILES, for a machine with esxDOS),
   and says how they went: on the status line, and in the border, green
   for none failed and red for any. A message box comes next; after
   ENTER the keys typed are echoed on the screen, each as the character
   and the PC scan code the backend gave, until EDIT (CAPS SHIFT + 1). */
#include <stdlib.h>
#include "platform.h"
#include "tcell.h"
#include "tcell_zx.h"
#include "conformance.h"

static u32 g_fails;
static int g_fail_row = 16;

/* What a gate that can read the Spectrum's memory reads (ZEsarUX's
   remote protocol, tools/zx/ci_zx_esxdos.sh): 'R' 'P', then the stage
   reached (1 checks running, 2 checks done, 3 keys all seen), the checks
   failed, and the keys that came back wrong; then, built for the Next,
   the page NextZXOS gave for saved screens (0 for none) and the cells a
   saved screen did not bring back (keep_check). Its address is in the
   link map as _zx_demo_result. */
unsigned char zx_demo_result[7] = { 'R', 'P', 0, 0, 0, 0, 0 };

#ifdef RP_ZX_NEXT
/* Saved screens: a pattern kept whole (slot 0) and in part (slot 1),
   painted over, and put back, every cell's colours checked. Answers the
   cells wrong, up to 255; a screen that was never kept comes back as
   every cell wrong. */
static u8 cell_attr(int r, int c) { return (u8)((r * 7 + c) & 0x7F); }

static unsigned keep_check(void)
{
    unsigned wrong = 0;
    int r, c, top = 4, rows = TCELL_KEEP_ROWS;

    for (r = 0; r < ZX_ROWS; r++)
        for (c = 0; c < ZX_COLS; c++) tcell_put(r, c, (u8)('A' + (r + c) % 26), cell_attr(r, c));
    tcell_keep(0, 0, ZX_ROWS);
    tcell_keep(1, top, rows);
    for (r = 0; r < ZX_ROWS; r++)
        for (c = 0; c < ZX_COLS; c++) tcell_put(r, c, ' ', 0x07);
    tcell_back(0, 0, ZX_ROWS);
    for (r = 0; r < ZX_ROWS; r++)
        for (c = 0; c < ZX_COLS; c++) if (tcell_attr(r, c) != cell_attr(r, c) && wrong < 255) wrong++;
    for (r = top; r < top + rows; r++)
        for (c = 0; c < ZX_COLS; c++) tcell_put(r, c, ' ', 0x07);
    tcell_back(1, top, rows);
    for (r = top; r < top + rows; r++)
        for (c = 0; c < ZX_COLS; c++) if (tcell_attr(r, c) != cell_attr(r, c) && wrong < 255) wrong++;
    return wrong;
}
#endif

static void report(const char *what)
{
    int col = 2;

    g_fails++;
    if (g_fail_row > 19) return;
    while (*what && col < ZX_COLS - 2) tcell_put(g_fail_row, col++, (u8)*what++, 0x4F);
    g_fail_row++;
}

static void text(int row, int col, const char *s, u8 attr)
{
    while (*s && col < ZX_COLS) tcell_put(row, col++, (u8)*s++, attr);
}

static void fill(int row, int col, int w, u8 attr)
{
    while (w-- > 0) tcell_put(row, col++, ' ', attr);
}

static void hex2(int row, int col, u8 v, u8 attr)
{
    static const char d[] = "0123456789ABCDEF";
    tcell_put(row, col, (u8)d[v >> 4], attr);
    tcell_put(row, col + 1, (u8)d[v & 15], attr);
}

static void draw_screen(void)
{
    int r, c;

    fill(0, 0, ZX_COLS, 0x70);
#ifdef RP_ZX_NEXT
    text(0, 1, "retroplat on the ZX Spectrum Next: 80 columns on the tilemap", 0x70);
#else
    text(0, 1, "retroplat on the ZX Spectrum: 64 columns, 4x8 cells", 0x70);
#endif

    /* A double-lined box. */
    tcell_put(2, 1, 0xC9, 0x1F);
    for (c = 2; c < 62; c++) tcell_put(2, c, 0xCD, 0x1F);
    tcell_put(2, 62, 0xBB, 0x1F);
    for (r = 3; r < 14; r++) {
        tcell_put(r, 1, 0xBA, 0x1F);
        fill(r, 2, 60, 0x1F);
        tcell_put(r, 62, 0xBA, 0x1F);
    }
    tcell_put(14, 1, 0xC8, 0x1F);
    for (c = 2; c < 62; c++) tcell_put(14, c, 0xCD, 0x1F);
    tcell_put(14, 62, 0xBC, 0x1F);

    /* The font, a row of 48 at a time. */
    for (c = 0; c < 48; c++) {
        tcell_put(3, 4 + c, (u8)(0x20 + c), 0x1F);
        tcell_put(4, 4 + c, (u8)(0x50 + c), 0x1F);
        tcell_put(5, 4 + c, (u8)(0xB0 + c), 0x1F);
    }
    text(7, 4, "The quick brown fox jumps over the lazy dog. 0123456789", 0x1F);
    text(8, 4, "THE QUICK BROWN FOX JUMPS OVER THE LAZY DOG! (#$%&*+-=?)", 0x1F);

    /* Colours: each PC background with white text, then reversed cells
       beside plain ones in one attribute square. */
    for (c = 0; c < 8; c++) {
        fill(10, 4 + c * 6, 6, (u8)((c << 4) | 0x0F));
        hex2(10, 6 + c * 6, (u8)(c << 4 | 0x0F), (u8)((c << 4) | 0x0F));
    }
    text(12, 4, "plain ", 0x1F);
    text(12, 10, "highlighted", 0x71);
    text(12, 21, " plain again", 0x1F);

    /* A single-lined box inside, with a T on each side. */
    tcell_put(16, 40, 0xDA, 0x07);
    for (c = 41; c < 60; c++) tcell_put(16, c, 0xC4, 0x07);
    tcell_put(16, 60, 0xBF, 0x07);
    tcell_put(17, 40, 0xC3, 0x07);
    for (c = 41; c < 60; c++) tcell_put(17, c, 0xC4, 0x07);
    tcell_put(17, 60, 0xB4, 0x07);
    tcell_put(18, 40, 0xC0, 0x07);
    for (c = 41; c < 60; c++) tcell_put(18, c, 0xC4, 0x07);
    tcell_put(18, 60, 0xD9, 0x07);
    tcell_put(16, 50, 0xC2, 0x07);
    tcell_put(17, 50, 0xC5, 0x07);
    tcell_put(18, 50, 0xC1, 0x07);
}

static char *put_str(char *p, const char *s)
{
    while (*s) *p++ = *s++;
    return p;
}

static char *put_num(char *p, u32 v)
{
    char d[10];
    int n = 0;

    do { d[n++] = (char)('0' + (int)(v % 10u)); v /= 10u; } while (v != 0 && n < 10);
    while (n > 0) *p++ = d[--n];
    return p;
}

static void status(const char *s, u8 attr)
{
    fill(23, 0, ZX_COLS, attr);
    text(23, 1, s, attr);
}

/* What tools/zx/ci_zx.sh types after ENTER, and what the backend must
   make of each: a; CAPS SHIFT+a; left (CAPS+5); DELETE (CAPS+0);
   SYMBOL SHIFT+p; EXTEND, s; EXTEND, 1; EXTEND, EXTEND, f. */
static const u8 g_expect[][3] = {
    { 'a', 0x1E, 0 },
    { 'A', 0x1E, TCELL_SHIFT_LSHIFT },
    { 0,   0x4B, 0 },
    { 8,   0x0E, 0 },
    { '"', 0x28, 0 },
    { 0x13, 0x1F, TCELL_SHIFT_CTRL },
    { 0,   0x3B, 0 },
    { 0,   0x21, TCELL_SHIFT_ALT }
};
#define N_EXPECT (sizeof(g_expect) / sizeof(g_expect[0]))

static void echo_keys(void)
{
    int col = 2, row = 21;
    u8 ascii, scan;
    u16 n = 0, wrong = 0;

    text(20, 1, "Keys (EDIT to stop): char, scan, shift", 0x07);
    tcell_cursor_show(WP_TRUE);
    for (;;) {
        u8 sh;
        tcell_cursor(row, col);
        tcell_key(&ascii, &scan);
        sh = tcell_shift();
        if (scan == 0x01 && sh == 0) break;
        if (n < N_EXPECT) {
            wp_bool ok = (wp_bool)(g_expect[n][0] == ascii && g_expect[n][1] == scan && g_expect[n][2] == sh);
            if (!ok) wrong++;
            n++;
            if (n == N_EXPECT) {
                outp(0xFE, wrong == 0 ? 5 : 3);   /* cyan: all as promised; magenta: not */
                zx_demo_result[4] = (unsigned char)wrong;
                zx_demo_result[2] = 3;
            }
        }
        if (col > ZX_COLS - 10) { fill(row, 0, ZX_COLS, 0x07); col = 2; }
        tcell_put(row, col, ascii >= 0x20 && ascii < 0x7F ? ascii : '.', 0x0E);
        hex2(row, col + 1, scan, 0x07);
        tcell_put(row, col + 3, (u8)('0' + (sh & 0x0F)), 0x05);
        col += 5;
    }
    tcell_cursor_show(WP_FALSE);
}

int main(void)
{
    static char line[64];
    plat_window *w = NULL;

    tcell_zx_open();
#ifdef RP_ZX_NEXT
    zx_demo_result[5] = tcell_zx_keep_page();
    zx_demo_result[6] = (unsigned char)keep_check();
    {
        int r, c;
        for (r = 0; r < ZX_ROWS; r++)
            for (c = 0; c < ZX_COLS; c++) tcell_put(r, c, ' ', 0x07);
    }
#endif
    draw_screen();
    status("Checking...", 0x70);
    zx_demo_result[2] = 1;

    g_fails = 0;
#ifdef ZX_FILES
    (void)rp_conformance_files("", report);
    /* A file left behind, for the gate to find on the host. */
    {
        plat_file *f;
        static const char words[] = "retroplat on esxDOS\r\n";
        if (plat_file_open("RPDEMO.TXT", PLAT_FILE_WRITE, &f) == WP_OK) {
            if (plat_file_write(f, (const u8 *)words, sizeof(words) - 1) != WP_OK) report("demo file: write");
            plat_file_close(f);
        } else {
            report("demo file: open");
        }
    }
#endif
    (void)rp_conformance_clipboard(report);
    (void)rp_conformance_clock(report);

    {
        char *p = line;
        const char *tail =
#ifdef ZX_FILES
            " failed (files, clipboard)";
#else
            " failed (clipboard; no esxDOS build)";
#endif
        p = put_str(p, "Conformance: ");
        p = put_num(p, g_fails);
        p = put_str(p, tail);
        *p = '\0';
    }
    status(line, (u8)(g_fails == 0 ? 0x2F : 0x4F));
    outp(0xFE, g_fails == 0 ? 4 : 2);     /* the border: green, or red */
    zx_demo_result[3] = (unsigned char)(g_fails > 255 ? 255 : g_fails);
    zx_demo_result[2] = 2;

    if (plat_window_create((const u8 *)"demo", 4, 0, 0, &w) == WP_OK) {
        plat_dialog_result dr;
        (void)plat_dialog_message(w, PLAT_DIALOG_OK,
                                  (const u8 *)"The Spectrum backend is running. Press ENTER.", 45, &dr);
        plat_window_destroy(w);
    }
    status(line, (u8)(g_fails == 0 ? 0x2F : 0x4F));   /* the box cleared the row; the caller repaints, as on DOS */
    echo_keys();
    tcell_zx_close();
    return 0;
}
