/* SPDX-License-Identifier: LGPL-2.1-or-later */
#ifndef RP_WIDEGLYPH_H
#define RP_WIDEGLYPH_H

#include "types.h"

/* The wide characters -- Japanese kana and Kanji, the CJK punctuation
   and the fullwidth forms -- two cells wide and drawn from a file,
   WPCJK.FNT, which tools/make_wide_font.py makes from Shinonome 16
   (tools/fonts/SHINONOME.txt). JIS X 0208's 6,652 wide characters are
   216 KB as 16x16 bitmaps, more than a 1MB machine can keep, so they
   are read from the file when drawn and kept in a small cache, which
   is allocated the first time one is wanted, never before.

   Which characters are wide does not depend on the file: it is Unicode's
   East Asian Width (Wide or Fullwidth) over the CJK blocks, compiled in.
   So text measures and lays out the same with the file or without; a
   wide character the file lacks, or every one when there is no file,
   is drawn as an empty box of the same width (glyphrun.h).

   The file's format is in tools/make_wide_font.py. */

/* Whether cp is a wide character: utf8_east_asian_wide (utf8.h). */
wp_bool rp_wide_is(u32 cp);

/* Where WPCJK.FNT is (a native path; copied). The file is not opened
   until a glyph is wanted. Setting it again closes the old one and
   empties the cache; NULL or "" means there is none. */
void rp_wide_set_file(const char *native_path);

/* cp's 16 rows, two bytes a row with bit 15 the leftmost pixel and row 0
   the top, the baseline under row 13; NULL when there is no file or cp
   is not in it. Points into the cache: good until the next call. */
const u16 *rp_wide_rows(u32 cp);

/* Closes the file and frees the cache and the directory: at exit, or
   to give the memory back. The next rp_wide_rows opens it again. */
void rp_wide_release(void);

#endif /* RP_WIDEGLYPH_H */
