/* SPDX-License-Identifier: LGPL-2.1-or-later */
#include <i86.h>
#include <bios.h>
#include "platform.h"
#include "metrics_dos_internal.h"

/* The text-cell screen (tcell.h) on a PC under DOS: the colour text
   page at B800, 80 x 25, the BIOS for the cursor (INT 10h) and the keys
   (INT 16h), the INT 33h mouse driver. Moved here from the DOS shell
   (platform/dos/app_shell.c until M28), whose comments these are. */

typedef unsigned char __far *dos_video_ptr;

static dos_video_ptr video_mem(void)
{
    return (dos_video_ptr)MK_FP(0xB800, 0);
}

int tcell_cols(void) { return DOS_SCREEN_COLS; }
int tcell_rows(void) { return DOS_SCREEN_ROWS; }

void tcell_put(int row, int col, u8 ch, u8 attr)
{
    dos_video_ptr vmem = video_mem();
    int offset;

    if (row < 0 || row >= DOS_SCREEN_ROWS || col < 0 || col >= DOS_SCREEN_COLS) return;
    offset = (row * DOS_SCREEN_COLS + col) * 2;
    vmem[offset] = ch;
    vmem[offset + 1] = dos_attr(attr);
}

u8 tcell_attr(int row, int col)
{
    if (row < 0 || row >= DOS_SCREEN_ROWS || col < 0 || col >= DOS_SCREEN_COLS) return 0;
    return video_mem()[(row * DOS_SCREEN_COLS + col) * 2 + 1];
}

/* The character stays; only the attribute byte changes. Bit 3 is the
   second font's while Japanese is shown: kept. */
void tcell_set_attr(int row, int col, u8 attr)
{
    dos_video_ptr vmem = video_mem();
    int offset;
    u8 font2;

    if (row < 0 || row >= DOS_SCREEN_ROWS || col < 0 || col >= DOS_SCREEN_COLS) return;
    offset = (row * DOS_SCREEN_COLS + col) * 2 + 1;
    font2 = (u8)(dos_wide_on() ? vmem[offset] & 0x08 : 0);
    vmem[offset] = (u8)(dos_attr(attr) | font2);
}

void tcell_cursor(int row, int col)
{
    union REGS regs;

    regs.h.ah = 0x02;
    regs.h.bh = 0x00;  /* page 0 */
    regs.h.dh = (unsigned char)row;
    regs.h.dl = (unsigned char)col;
    int86(0x10, &regs, &regs);
}

/* Hidden by the "no cursor" shape (start line bit 5), and the shape it
   had put back after. */
static wp_bool g_cursor_hidden = WP_FALSE;
static unsigned short g_cursor_shape = 0x0607;

void tcell_cursor_show(wp_bool show)
{
    union REGS regs;

    if (show == !g_cursor_hidden) return;
    if (!show) {
        regs.h.ah = 0x03;
        regs.h.bh = 0;
        int86(0x10, &regs, &regs);
        g_cursor_shape = regs.w.cx;
    }
    regs.h.ah = 0x01;
    regs.w.cx = show ? g_cursor_shape : 0x2000;
    int86(0x10, &regs, &regs);
    g_cursor_hidden = (wp_bool)!show;
}

/* Far: the 64 KB near data group (DGROUP) has no room for them. */
static unsigned char __far g_keep_screen[DOS_SCREEN_COLS * DOS_SCREEN_ROWS * 2];
static unsigned char __far g_keep_box[TCELL_KEEP_ROWS * DOS_SCREEN_COLS * 2];

static void keep_copy(int slot, int top, int rows, wp_bool keep)
{
    dos_video_ptr v = video_mem();
    unsigned char __far *buf = slot == 0 ? g_keep_screen : g_keep_box;
    unsigned i, base, n;

    if (slot == 0) { top = 0; rows = DOS_SCREEN_ROWS; }
    if (top < 0 || rows <= 0 || (slot != 0 && rows > TCELL_KEEP_ROWS) || top + rows > DOS_SCREEN_ROWS) return;
    base = (unsigned)top * DOS_SCREEN_COLS * 2;
    n = (unsigned)rows * DOS_SCREEN_COLS * 2;
    for (i = 0; i < n; i++) {
        if (keep) buf[i] = v[base + i];
        else v[base + i] = buf[i];
    }
}

void tcell_keep(int slot, int top, int rows) { keep_copy(slot, top, rows, WP_TRUE); }
void tcell_back(int slot, int top, int rows) { keep_copy(slot, top, rows, WP_FALSE); }

void tcell_frame_begin(void) { dos_codepage_frame_begin(); }
wp_bool tcell_frame_end(void) { return dos_codepage_frame_end(); }

/* Blocks until a key is available (BIOS INT 16h AH=00h). */
void tcell_key(u8 *ascii, u8 *scan)
{
    union REGS regs;

    regs.h.ah = 0x00;
    int86(0x16, &regs, &regs);
    *ascii = regs.h.al;
    *scan = regs.h.ah;
}

/* A PC keyboard's characters are all one byte. */
u32 tcell_key_codepoint(void)
{
    return 0;
}

/* Whether a key is waiting, from the BIOS (INT 16h AH=01h: ZF clear when
   one is). Not kbhit(): Watcom's asks DOS (INT 21h AH=0Bh), and DOS takes
   its own control keys out of the buffer on that call whatever BREAK
   says -- Ctrl+C to stop the program, Ctrl+S to pause, Ctrl+P to echo
   the screen to PRN. Ctrl+P never reached RetroWP's Print on a MiSTer
   ao486's MS-DOS 7, and the echo into a printer port with no printer
   froze it. (DOSBox's DOS implements none of them, so it never showed.)
   INT 16h AH=01h answers in ZF, which int86's REGS does not carry (its
   cflag is the carry alone); the C library's BIOS call reads it. */
wp_bool tcell_key_waiting(void)
{
    return (wp_bool)(_bios_keybrd(_KEYBRD_READY) != 0);
}

/* BIOS INT 16h AH=02h: bit0=RShift bit1=LShift bit2=Ctrl bit3=Alt. */
u8 tcell_shift(void)
{
    union REGS regs;

    regs.h.ah = 0x02;
    int86(0x16, &regs, &regs);
    return regs.h.al;
}

/* Lets DOS and whatever sits under it (a TSR, the emulator's host)
   breathe while the shell waits for a key or a click. */
void tcell_idle(void)
{
    union REGS regs;

    int86(0x28, &regs, &regs);
}

/* The mouse, through the INT 33h driver every DOS mouse ships with
   (and DOSBox provides). In text mode the driver reports virtual pixels
   -- eight per cell both ways -- and draws its own reverse-video block
   cursor straight into video memory, which is why the shell hides it
   before writing cells and shows it after: a cell written under the
   driver's cursor is restored to the OLD contents when the cursor next
   moves. No driver, no mouse: every call below is a no-op then. */
static wp_bool g_mouse = WP_FALSE;

void tcell_mouse_open(void)
{
    union REGS regs;

    regs.x.ax = 0x0000;
    int86(0x33, &regs, &regs);
    g_mouse = (wp_bool)(regs.x.ax == 0xFFFF);
}

void tcell_mouse_show(wp_bool show)
{
    union REGS regs;

    if (!g_mouse) return;
    regs.x.ax = show ? 0x0001 : 0x0002;
    int86(0x33, &regs, &regs);
}

/* WP_TRUE once per press of the left button, with the cell it was
   pressed in. Function 5 (button press information) rather than 3
   (status): it counts presses since the last call and reports where the
   last one was, so a click whose press and release both fall between
   two polls -- an ordinary quick click does -- is still seen. */
wp_bool tcell_mouse_pressed(int *col, int *row)
{
    union REGS regs;

    if (!g_mouse) return WP_FALSE;
    regs.x.ax = 0x0005;
    regs.x.bx = 0x0000;   /* the left button */
    int86(0x33, &regs, &regs);
    if (regs.x.bx == 0) return WP_FALSE;
    *col = regs.x.cx / 8;
    *row = regs.x.dx / 8;
    return WP_TRUE;
}

/* Whether the left button is down now (function 3), and where. */
wp_bool tcell_mouse_held(int *col, int *row)
{
    union REGS regs;

    if (!g_mouse) return WP_FALSE;
    regs.x.ax = 0x0003;
    int86(0x33, &regs, &regs);
    if (!(regs.x.bx & 1)) return WP_FALSE;
    *col = regs.x.cx / 8;
    *row = regs.x.dx / 8;
    return WP_TRUE;
}
