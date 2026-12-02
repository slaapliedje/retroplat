#!/usr/bin/env python3
# SPDX-License-Identifier: LGPL-2.1-or-later
"""tools/fonts/shnmk16.bdf.gz -> WPCJK.FNT, the wide characters' drawings.

Run from retroplat's root:  python3 tools/make_wide_font.py [OUT]
(OUT defaults to build/WPCJK.FNT)

The font is Shinonome 16 (tools/fonts/SHINONOME.txt: public domain), JIS
X 0208 at 16x16. A character goes in under every Unicode codepoint JIS
X 0208 maps it to, by both the JIS table (Python's euc_jp) and Windows'
(cp932), as long as Unicode's East Asian Width calls that codepoint Wide
or Fullwidth: the rest of JIS -- its Greek, Cyrillic, Latin-1 and the
symbols Unicode calls Ambiguous -- is drawn narrow, by the face or by
retroplat's own script glyphs (glyphrun.h), never from this file.

The file, all numbers big-endian (include/wideglyph.h reads it):

  0   4  "RWCJ"
  4   2  version, 1
  6   1  glyph width in pixels, 16
  7   1  glyph height in rows, 16
  8   1  the baseline: rows above it (14; row 0 the top)
  9   1  0
  10  2  pages: how many 256-codepoint pages have glyphs
  12  4  glyphs: how many there are
  16  pages x 36: the page directory, by page number:
         2  page number (codepoint >> 8)
         2  the index of the page's first glyph
         32 a bit per codepoint of the page, bit 7 of byte 0 the first:
            set when it has a glyph; its index is the page's first plus
            the set bits before it
  then glyphs x 32: each glyph's 16 rows, two bytes a row, bit 15 the
  leftmost pixel.
"""

import gzip
import os
import struct
import sys
import unicodedata

HERE = os.path.dirname(os.path.abspath(__file__))
SRC = os.path.join(HERE, 'fonts', 'shnmk16.bdf.gz')
DEFAULT_OUT = os.path.join(HERE, '..', 'build', 'WPCJK.FNT')
W = H = 16
BASELINE = 14


def read_bdf(path):
    """JIS code (0x2121...) -> 16 row words."""
    glyphs = {}
    with gzip.open(path, 'rt', encoding='ascii') as f:
        enc = None
        bbx = None
        rows = None
        for line in f:
            p = line.split()
            if not p:
                continue
            if p[0] == 'ENCODING':
                enc = int(p[1])
            elif p[0] == 'BBX':
                bbx = tuple(int(v) for v in p[1:5])
            elif p[0] == 'BITMAP':
                rows = []
            elif p[0] == 'ENDCHAR':
                bw, bh, bx, by = bbx
                # Place the box in the 16x16 cell whose bottom is 2 below
                # the baseline (the font's FONTBOUNDINGBOX 16 16 0 -2).
                cell = [0] * H
                top = BASELINE - (by + bh)
                for i, r in enumerate(rows):
                    y = top + i
                    if 0 <= y < H:
                        cell[y] = (r >> bx) & 0xFFFF if bx >= 0 else (r << -bx) & 0xFFFF
                glyphs[enc] = cell
                rows = None
            elif rows is not None:
                v = int(p[0], 16)
                nbits = 4 * len(p[0])
                rows.append((v << (16 - nbits)) & 0xFFFF if nbits <= 16 else v >> (nbits - 16))
    return glyphs


def wide(cp):
    return unicodedata.east_asian_width(chr(cp)) in ('W', 'F')


def unicode_of(jis):
    """Every codepoint JIS code jis maps to, by the JIS table and cp932."""
    euc = bytes([(jis >> 8) | 0x80, (jis & 0xFF) | 0x80])
    out = set()
    try:
        ch = euc.decode('euc_jp')
    except UnicodeDecodeError:
        return out
    out.add(ord(ch))
    try:
        out.add(ord(ch.encode('shift_jis').decode('cp932')))
    except (UnicodeEncodeError, UnicodeDecodeError):
        pass
    return out


def main():
    out_path = sys.argv[1] if len(sys.argv) > 1 else DEFAULT_OUT
    bdf = read_bdf(SRC)
    by_cp = {}
    for jis, rows in bdf.items():
        for cp in unicode_of(jis):
            if cp <= 0xFFFF and wide(cp) and cp not in by_cp:
                by_cp[cp] = rows
    # U+3000, the ideographic space, is blank in the font and must stay so.
    cps = sorted(by_cp)
    pages = sorted({cp >> 8 for cp in cps})
    directory = b''
    glyph_data = b''
    index = 0
    for page in pages:
        bits = bytearray(32)
        first = index
        for cp in cps:
            if cp >> 8 != page:
                continue
            lo = cp & 0xFF
            bits[lo >> 3] |= 0x80 >> (lo & 7)
            glyph_data += struct.pack('>16H', *by_cp[cp])
            index += 1
        directory += struct.pack('>HH', page, first) + bytes(bits)
    header = b'RWCJ' + struct.pack('>HBBBBHI', 1, W, H, BASELINE, 0, len(pages), len(cps))
    os.makedirs(os.path.dirname(os.path.abspath(out_path)), exist_ok=True)
    with open(out_path, 'wb') as f:
        f.write(header + directory + glyph_data)
    kana = sum(1 for cp in cps if 0x3040 <= cp <= 0x30FF)
    han = sum(1 for cp in cps if 0x4E00 <= cp <= 0x9FFF)
    print('%s: %d glyphs (%d kana, %d Kanji), %d pages, %d bytes'
          % (out_path, len(cps), kana, han, len(pages), len(header + directory + glyph_data)))


if __name__ == '__main__':
    main()
