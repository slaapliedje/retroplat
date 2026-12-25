/* SPDX-License-Identifier: LGPL-2.1-or-later */
/* The QL backend's demonstration and smoke test (tools/ql/ci_ql.sh).

   It draws a screen through the text-cell seam and platform.h -- a
   title bar, a double-lined box, the font, the colours and a status
   line -- then runs the file and clipboard checks of tests/conformance.c
   and says on the status line how they went. A message box comes next;
   after ENTER the keys typed are echoed on the screen, each as the
   character and the PC scan code the backend gave, until ESC. */
#include <stdlib.h>
#include "platform.h"
#include "tcell.h"
#include "tcell_ql.h"
#include "conformance.h"

/* The result, for tools/ql/ci_ql.sh to find in the QL's memory by its
   first eight bytes ("RPQLDEMO", written at run time so no copy of the
   program file can be mistaken for it): then the stage (1 checking, 2
   checked, 3 keys done, 4 ended), failures, keys wrong. */
unsigned char ql_demo_result[12];

/* Where the demo's files go: QDOS's device and directory, with the
   underscore that joins a name to them. */
#ifndef QL_DIR
#define QL_DIR "win1_"
#endif

/* C68: no "Press any key" when the program ends. */
char *_endmsg = NULL;

static u32 g_fails;
static int g_fail_row = 16;

static void report(const char *what)
{
    int col = 2;

    g_fails++;
    if (g_fail_row > 19) return;
    while (*what && col < QL_COLS - 2) tcell_put(g_fail_row, col++, (u8)*what++, 0x4F);
    g_fail_row++;
}

static void text(int row, int col, const char *s, u8 attr)
{
    while (*s && col < QL_COLS) tcell_put(row, col++, (u8)*s++, attr);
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

    fill(0, 0, QL_COLS, 0x70);
    text(0, 1, "retroplat on the Sinclair QL: 64 columns in MODE 8", 0x70);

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
    fill(23, 0, QL_COLS, attr);
    text(23, 1, s, attr);
}

/* What tools/ql/ci_ql.sh types after ENTER, and what the backend must
   make of each: a; SHIFT+a; left; Backspace (CTRL+left); SHIFT+';
   CTRL+s; F1; ALT+f; Home (ALT+left); Page Down (SHIFT+down); the pound
   sign. */
static const u8 g_expect[][3] = {
    { 'a', 0x1E, 0 },
    { 'A', 0x1E, TCELL_SHIFT_LSHIFT },
    { 0,   0x4B, 0 },
    { 8,   0x0E, 0 },
    { '"', 0x28, 0 },
    { 0x13, 0x1F, TCELL_SHIFT_CTRL },
    { 0,   0x3B, 0 },
    { 0,   0x21, TCELL_SHIFT_ALT },
    { 0,   0x47, 0 },
    { 0,   0x51, 0 },
    { 0,   TCELL_SCAN_UNICODE, 0 }
};
#define N_EXPECT (sizeof(g_expect) / sizeof(g_expect[0]))

static void echo_keys(void)
{
    int col = 2, row = 21;
    u8 ascii, scan;
    u16 n = 0, wrong = 0;

    text(20, 1, "Keys (ESC to stop): char, scan, shift", 0x07);
    tcell_cursor_show(WP_TRUE);
    for (;;) {
        u8 sh;
        tcell_cursor(row, col);
        tcell_key(&ascii, &scan);
        sh = tcell_shift();
        if (scan == 0x01 && sh == 0) break;
        if (n < N_EXPECT) {
            wp_bool ok = (wp_bool)(g_expect[n][0] == ascii && g_expect[n][1] == scan && g_expect[n][2] == sh);
            if (scan == TCELL_SCAN_UNICODE && tcell_key_codepoint() != 0xA3) ok = WP_FALSE;
            if (!ok) wrong++;
            n++;
            if (n == N_EXPECT) {
                ql_demo_result[10] = (unsigned char)wrong;
                ql_demo_result[8] = 3;
            }
        }
        if (col > QL_COLS - 10) { fill(row, 0, QL_COLS, 0x07); col = 2; }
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
    /* One less than each letter, so the program holds no copy of it. */
    static const char sig[8] = { 'Q', 'O', 'P', 'K', 'C', 'D', 'L', 'N' };
    plat_window *w = NULL;
    int i;

    for (i = 0; i < 8; i++) ql_demo_result[i] = (unsigned char)(sig[i] + 1);
    if (!tcell_ql_open()) return 1;
    draw_screen();
    status("Checking...", 0x70);
    ql_demo_result[8] = 1;

    g_fails = 0;
    (void)rp_conformance_files(QL_DIR, report);
    /* A file left behind, for the gate to find on the host. */
    {
        plat_file *f;
        static const char words[] = "retroplat on QDOS\r\n";
        if (plat_file_open(QL_DIR "rpdemo.txt", PLAT_FILE_WRITE, &f) == WP_OK) {
            if (plat_file_write(f, (const u8 *)words, sizeof(words) - 1) != WP_OK) report("demo file: write");
            plat_file_close(f);
        } else {
            report("demo file: open");
        }
    }
    (void)rp_conformance_clipboard(report);
    (void)rp_conformance_clock(report);
    /* The clock: a second asleep reads as a second (the frame counter on
       QDOS's poll list, which keeps going while the job sleeps). */
    {
        u32 t0 = plat_ticks_ms(), dt;
        plat_sleep_ms(1000);
        dt = plat_ticks_ms() - t0;
        if (dt < 900uL || dt > 1300uL) report("clock: a 1 s sleep did not read as 1 s");
    }

    {
        char *p = line;
        p = put_str(p, "Conformance: ");
        p = put_num(p, g_fails);
        p = put_str(p, " failed (files, clipboard, clock)");
        *p = '\0';
    }
    status(line, (u8)(g_fails == 0 ? 0x2F : 0x4F));
    ql_demo_result[9] = (unsigned char)(g_fails > 255 ? 255 : g_fails);
    ql_demo_result[8] = 2;

    if (plat_window_create((const u8 *)"demo", 4, 0, 0, &w) == WP_OK) {
        plat_dialog_result dr;
        (void)plat_dialog_message(w, PLAT_DIALOG_OK,
                                  (const u8 *)"The QL backend is running. Press ENTER.", 39, &dr);
        plat_window_destroy(w);
    }
    status(line, (u8)(g_fails == 0 ? 0x2F : 0x4F));
    echo_keys();
    ql_demo_result[8] = 4;
    tcell_ql_close();
    return 0;
}
