/* SPDX-License-Identifier: LGPL-2.1-or-later */
#ifndef RP_TCELL_H
#define RP_TCELL_H

#include "types.h"
#include "platform.h"

/* The text-cell screen: what a backend whose screen is a grid of
   character cells gives the code shared between such backends -- the
   cell metrics and dialogs here (metrics_tcell.c, dialog_tcell.c) and a
   text-mode application shell. DOS keeps it in the video memory at B800
   with the BIOS for keys (backends/dos/tcell_dos.c); Unix in a buffer
   that curses puts on the terminal (backends/unix/tcell_unix.c).

   Not part of the seam's four headers: only a backend of this kind
   and an application written for one include it.

   A cell holds a character and a PC text attribute: foreground in the
   low nibble (bit 3 bright), background in the high. Characters given
   here are code page 437, the PC's own -- ASCII, and the box-drawing
   characters every PC's character ROM has; a backend that is not a PC
   shows the same picture with what its terminal has. A document's text
   reaches the cells through plat_draw_text, which each backend
   implements for its own screen. */

/* Data that DOS keeps out of its 64 KB near data group. */
#if defined(__WATCOMC__) && !defined(__386__)
#define TCELL_FAR __far
#else
#define TCELL_FAR
#endif

/* One cell is a tenth of an inch wide and a sixth tall: 10 characters
   and 6 lines to the inch, the typewriter's and the line printer's
   convention, which the PC's text mode follows. 1440 twips an inch. */
#define TCELL_CELL_WIDTH_TWIPS  144
#define TCELL_CELL_HEIGHT_TWIPS 240

/* plat_font on this kind of screen (metrics_tcell.c). There is one cell
   and one face; the size is kept for the engine's arithmetic, bold is
   the bright attribute. */
typedef struct {
    i32     size_twips;
    wp_bool bold;
} tcell_font;

i32 tcell_twips_to_col(i32 twips);
i32 tcell_twips_to_row(i32 twips);
i32 tcell_col_to_twips(i32 col);
i32 tcell_row_to_twips(i32 row);

/* The cells text takes: two for a wide character, one for any other. */
u32 tcell_text_cells(const u8 *utf8, u32 len);

/* Code page 437's upper half, 0x80-0xFF, as Unicode (cp437.c). */
extern const u16 tcell_cp437_hi[128];

/* The nearest of the PC's 16 text colours to r,g,b: count 16 for a
   foreground, 8 for a background (bit 7 is blink, color.c). */
u8 tcell_color(u8 r, u8 g, u8 b, u8 count);

/* -- What each backend gives --------------------------------------- */

/* The screen's size in cells; it may change between two key reads
   (a terminal window resized), never during a frame. */
int tcell_cols(void);
int tcell_rows(void);

/* A cell: `ch` in code page 437. Off the screen, nothing. */
void tcell_put(int row, int col, u8 ch, u8 attr);

/* A cell's attribute, read and changed with its character kept. */
u8   tcell_attr(int row, int col);
void tcell_set_attr(int row, int col, u8 attr);

/* The text cursor at a cell; a row at or past tcell_rows() puts it out
   of sight. Shown from the start; hidden and shown again around a
   dialog with its shape kept. */
void tcell_cursor(int row, int col);
void tcell_cursor_show(wp_bool show);

/* Rows of the screen kept and put back, for what goes over them: slot 0
   the whole screen (the menus), slot 1 up to TCELL_KEEP_ROWS rows (a
   dialog's box: a form's fields and four rows of frame and title, or a
   choice's nine options and four). */
#define TCELL_KEEP_ROWS (PLAT_FORM_MAX_FIELDS + 5)
void tcell_keep(int slot, int top, int rows);
void tcell_back(int slot, int top, int rows);

/* A frame: the cells of one full repaint. tcell_frame_end answers
   whether it has to be painted again (DOS: the characters it showed
   needed another code page or the second font). */
void    tcell_frame_begin(void);
wp_bool tcell_frame_end(void);

/* Keys, as a PC keyboard gives them: the character (0 for a key that
   has none, 0xE0 for one of the grey keys on an enhanced keyboard) and
   the set 1 scan code. A backend that is not a PC translates into this.
   TCELL_SCAN_RESIZE (character 0) says the screen's size has changed. */
#define TCELL_SCAN_RESIZE 0xFF
/* TCELL_SCAN_UNICODE (character 0): a character past one byte, typed on
   a terminal that sends Unicode; tcell_key_codepoint says which. */
#define TCELL_SCAN_UNICODE 0xFE
void    tcell_key(u8 *ascii, u8 *scan);
u32     tcell_key_codepoint(void);
wp_bool tcell_key_waiting(void);

/* The modifiers as the BIOS reports them: bit 0 right Shift, bit 1 left
   Shift, bit 2 Ctrl, bit 3 Alt. A terminal that cannot tell reports
   what came with the key being read, and nothing between keys -- so Alt
   pressed and let go alone, which opens the menus on a PC, never shows
   there. */
#define TCELL_SHIFT_RSHIFT 0x01
#define TCELL_SHIFT_LSHIFT 0x02
#define TCELL_SHIFT_CTRL   0x04
#define TCELL_SHIFT_ALT    0x08
u8 tcell_shift(void);

/* While waiting for a key or a click, the rest of the machine runs. */
void tcell_idle(void);

/* The mouse, in cells. Without one: no presses, never held. Hidden
   while the cells under it are written. */
void    tcell_mouse_open(void);
void    tcell_mouse_show(wp_bool show);
wp_bool tcell_mouse_pressed(int *col, int *row);
wp_bool tcell_mouse_held(int *col, int *row);

#endif /* RP_TCELL_H */
