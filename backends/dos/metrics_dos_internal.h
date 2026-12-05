/* SPDX-License-Identifier: LGPL-2.1-or-later */
#ifndef WP_DOS_METRICS_INTERNAL_H
#define WP_DOS_METRICS_INTERNAL_H

#include "types.h"
#include "tcell.h"

/* Private to the DOS backend and the text-mode shell that runs on it:
   what DOS adds to the text-cell screen (tcell.h) -- its fixed 80 x 25
   screen in the video memory at B800, its code pages and the second
   font. The cell metrics, the dialogs and the shell are shared with
   other text-cell backends now (backends/textcell). */
#define DOS_SCREEN_COLS 80
#define DOS_SCREEN_ROWS 25

/* The screen's code page (draw_dos.c): a full repaint is a frame,
   begun and ended with these; frame_end loads the page the frame's
   characters needed and answers WP_TRUE when it changed, for the caller
   to paint again. reset puts 437 back, before the program leaves. */
void dos_codepage_frame_begin(void);
wp_bool dos_codepage_frame_end(void);
u16 dos_codepage_shown(void);
void dos_codepage_reset(void);

/* The wide characters, Japanese (draw_dos.c, "The second font"): two
   cells each, from 256 more characters an EGA or VGA shows where bit 3
   of a cell's attribute is set -- the bit that otherwise means bright.
   While they are on, dos_wide_on, every attribute written straight to
   video memory goes through dos_attr, which takes the bit off and keeps
   the text readable; off, it answers the attribute as it is. */
wp_bool dos_wide_on(void);
u8 dos_attr(u8 attr);

#endif /* WP_DOS_METRICS_INTERNAL_H */
