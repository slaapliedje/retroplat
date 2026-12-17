/* SPDX-License-Identifier: LGPL-2.1-or-later */
#ifndef RP_TCELL_ZX_H
#define RP_TCELL_ZX_H

#include "types.h"
#include "tcell.h"

/* The ZX Spectrum's text-cell screen (backends/textcell/tcell.h): 64
   columns of 4x8-pixel cells on the 256x192 bitmap, in 24 rows -- or,
   built with RP_ZX_NEXT, 80 columns on the Spectrum Next's tilemap, each
   cell with its own colours. tcell_zx_open clears the screen and takes
   it over; tcell_zx_close clears it again and gives it back. */

#ifdef RP_ZX_NEXT
#define ZX_COLS 80
#else
#define ZX_COLS 64
#endif
#define ZX_ROWS 24

wp_bool tcell_zx_open(void);
void    tcell_zx_close(void);

/* The 50 Hz frame counter the ROM's interrupt keeps (FRAMES, 23672):
   timer_zx.c's clock and tcell_zx.c's key repeat. */
u32 zx_frames(void);

#ifdef RP_ZX_NEXT
/* The 8K page of the Next's RAM that NextZXOS gave for saved screens
   (tcell_keep), 0 when they come from the heap instead. */
u8 tcell_zx_keep_page(void);
#endif

#endif
