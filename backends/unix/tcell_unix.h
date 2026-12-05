/* SPDX-License-Identifier: LGPL-2.1-or-later */
#ifndef RP_TCELL_UNIX_H
#define RP_TCELL_UNIX_H

#include "tcell.h"

/* Private to the Unix backend: draw_unix.c puts a document's text in
   the cells as Unicode, where tcell_put takes code page 437. A wide
   character fills its cell and the next, which holds TCELL_WIDE_NEXT. */
#define TCELL_WIDE_NEXT 0xFFFFFFFFul
void tcell_unix_put_cp(int row, int col, u32 cp, u8 attr);

/* Whether the terminal shows wide characters (it takes UTF-8). */
wp_bool tcell_unix_wide_ok(void);

/* curses on and off: before anything is drawn, and as the program
   leaves. WP_FALSE when the screen's cells could not be had. */
wp_bool tcell_unix_open(void);
void    tcell_unix_close(void);

#endif /* RP_TCELL_UNIX_H */
