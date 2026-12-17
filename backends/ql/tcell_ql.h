/* SPDX-License-Identifier: LGPL-2.1-or-later */
#ifndef RP_TCELL_QL_H
#define RP_TCELL_QL_H

#include "types.h"
#include "tcell.h"

/* The Sinclair QL's text-cell screen (backends/textcell/tcell.h): 64
   columns of 4-pixel cells in 25 rows of 10 lines, drawn straight into
   the screen in the QL's 8-colour mode (256 x 256) with the Spectrum
   backend's font (backends/zx/font4x8.h). tcell_ql_open switches the
   screen to 8-colour mode, clears it and takes it over, and opens the
   console channel the keys come through; tcell_ql_close puts the mode
   back and closes the channel. */

#define QL_COLS 64
#define QL_ROWS 25

wp_bool tcell_ql_open(void);
void    tcell_ql_close(void);

/* Frames (50 a second) since the program first asked: system_ql.c's
   clock, kept on QDOS's poll list. */
u32 ql_frames(void);

#endif
