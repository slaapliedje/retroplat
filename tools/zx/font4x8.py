#!/usr/bin/env python3
# SPDX-License-Identifier: LGPL-2.1-or-later
"""Writes backends/zx/font4x8.h: the 4x8 font of the Spectrum backend's
64-column screen, drawn here for retroplat (not taken from any other
font). One cell is 4 pixels wide and 8 high; a letter uses the left
three columns, so the fourth is the space between letters, and the box
drawing characters reach all four so their lines join.

Each glyph below is eight rows; '#' is ink. Rows 1-5 hold a capital,
rows 6-7 a descender. Characters with no drawing here are a small box.

    python3 tools/zx/font4x8.py > backends/zx/font4x8.h
"""
import sys

G = {}

def g(code, *rows):
    rows = list(rows)
    assert len(rows) == 8, (hex(code), rows)
    G[code] = [r.ljust(4)[:4] for r in rows]

def t(ch, *rows):
    g(ord(ch), *rows)

E = '    '
t(' ', E,E,E,E,E,E,E,E)
t('!', E,' #',' #',' #',E,' #',E,E)
t('"', E,'# #','# #',E,E,E,E,E)
t('#', E,'# #','###','# #','###','# #',E,E)
t('$', ' #',' ##','#  ',' # ','  #','## ',' # ',E)
t('%', E,'# #','  #',' # ','#  ','# #',E,E)
t('&', E,' # ','# #',' # ','# #',' ##',E,E)
t("'", E,' #',' #',E,E,E,E,E)
t('(', E,'  #',' # ',' # ',' # ','  #',E,E)
t(')', E,'#  ',' # ',' # ',' # ','#  ',E,E)
t('*', E,E,'# #',' # ','# #',E,E,E)
t('+', E,E,' # ','###',' # ',E,E,E)
t(',', E,E,E,E,E,' # ','#  ',E)
t('-', E,E,E,'###',E,E,E,E)
t('.', E,E,E,E,E,' # ',E,E)
t('/', E,'  #','  #',' # ','#  ','#  ',E,E)
t('0', E,'###','# #','# #','# #','###',E,E)
t('1', E,' # ','## ',' # ',' # ','###',E,E)
t('2', E,'###','  #','###','#  ','###',E,E)
t('3', E,'###','  #',' ##','  #','###',E,E)
t('4', E,'# #','# #','###','  #','  #',E,E)
t('5', E,'###','#  ','###','  #','###',E,E)
t('6', E,'###','#  ','###','# #','###',E,E)
t('7', E,'###','  #','  #',' # ',' # ',E,E)
t('8', E,'###','# #','###','# #','###',E,E)
t('9', E,'###','# #','###','  #','###',E,E)
t(':', E,E,' # ',E,' # ',E,E,E)
t(';', E,E,' # ',E,' # ','#  ',E,E)
t('<', E,'  #',' # ','#  ',' # ','  #',E,E)
t('=', E,E,'###',E,'###',E,E,E)
t('>', E,'#  ',' # ','  #',' # ','#  ',E,E)
t('?', E,'###','  #',' ##',E,' # ',E,E)
t('@', E,' # ','# #','###','#  ',' ##',E,E)
t('A', E,' # ','# #','###','# #','# #',E,E)
t('B', E,'## ','# #','## ','# #','## ',E,E)
t('C', E,' ##','#  ','#  ','#  ',' ##',E,E)
t('D', E,'## ','# #','# #','# #','## ',E,E)
t('E', E,'###','#  ','## ','#  ','###',E,E)
t('F', E,'###','#  ','## ','#  ','#  ',E,E)
t('G', E,' ##','#  ','# #','# #',' ##',E,E)
t('H', E,'# #','# #','###','# #','# #',E,E)
t('I', E,'###',' # ',' # ',' # ','###',E,E)
t('J', E,'  #','  #','  #','# #',' # ',E,E)
t('K', E,'# #','# #','## ','# #','# #',E,E)
t('L', E,'#  ','#  ','#  ','#  ','###',E,E)
t('M', E,'# #','###','###','# #','# #',E,E)
t('N', E,'## ','# #','# #','# #','# #',E,E)
t('O', E,' # ','# #','# #','# #',' # ',E,E)
t('P', E,'## ','# #','## ','#  ','#  ',E,E)
t('Q', E,' # ','# #','# #','# #',' # ','  #',E)
t('R', E,'## ','# #','## ','# #','# #',E,E)
t('S', E,' ##','#  ',' # ','  #','## ',E,E)
t('T', E,'###',' # ',' # ',' # ',' # ',E,E)
t('U', E,'# #','# #','# #','# #','###',E,E)
t('V', E,'# #','# #','# #',' # ',' # ',E,E)
t('W', E,'# #','# #','###','###','# #',E,E)
t('X', E,'# #','# #',' # ','# #','# #',E,E)
t('Y', E,'# #','# #',' # ',' # ',' # ',E,E)
t('Z', E,'###','  #',' # ','#  ','###',E,E)
t('[', E,' ##',' # ',' # ',' # ',' ##',E,E)
t('\\', E,'#  ','#  ',' # ','  #','  #',E,E)
t(']', E,'## ',' # ',' # ',' # ','## ',E,E)
t('^', E,' # ','# #',E,E,E,E,E)
t('_', E,E,E,E,E,E,'###',E)
t('`', E,'#  ',' # ',E,E,E,E,E)
t('a', E,E,' ##','# #','# #',' ##',E,E)
t('b', E,'#  ','## ','# #','# #','## ',E,E)
t('c', E,E,' ##','#  ','#  ',' ##',E,E)
t('d', E,'  #',' ##','# #','# #',' ##',E,E)
t('e', E,E,' # ','###','#  ',' ##',E,E)
t('f', E,'  #',' # ','###',' # ',' # ',E,E)
t('g', E,E,' ##','# #','# #',' ##','  #','## ')
t('h', E,'#  ','## ','# #','# #','# #',E,E)
t('i', E,' # ',E,'## ',' # ','###',E,E)
t('j', E,'  #',E,'  #','  #','  #','# #',' # ')
t('k', E,'#  ','# #','## ','## ','# #',E,E)
t('l', E,'## ',' # ',' # ',' # ','###',E,E)
t('m', E,E,'## ','###','###','# #',E,E)
t('n', E,E,'## ','# #','# #','# #',E,E)
t('o', E,E,' # ','# #','# #',' # ',E,E)
t('p', E,E,'## ','# #','# #','## ','#  ','#  ')
t('q', E,E,' ##','# #','# #',' ##','  #','  #')
t('r', E,E,'# #','## ','#  ','#  ',E,E)
t('s', E,E,' ##','## ',' ##','## ',E,E)
t('t', E,' # ','###',' # ',' # ','  #',E,E)
t('u', E,E,'# #','# #','# #',' ##',E,E)
t('v', E,E,'# #','# #',' # ',' # ',E,E)
t('w', E,E,'# #','###','###',' # ',E,E)
t('x', E,E,'# #',' # ',' # ','# #',E,E)
t('y', E,E,'# #','# #','# #',' ##','  #','## ')
t('z', E,E,'###',' ##','#  ','###',E,E)
t('{', E,' ##',' # ','#  ',' # ',' ##',E,E)
t('|', E,' # ',' # ',' # ',' # ',' # ',' # ',E)
t('}', E,'## ',' # ','  #',' # ','## ',E,E)
t('~', E,E,' ##','## ',E,E,E,E)

# Arrows and markers the text shells draw (code page 437's low codes).
g(0x10, E,'#  ','## ','###','## ','#  ',E,E)       # right-pointing
g(0x11, E,'  #',' ##','###',' ##','  #',E,E)       # left-pointing
g(0x18, E,' # ','###',' # ',' # ',' # ',E,E)       # up arrow
g(0x19, E,' # ',' # ',' # ','###',' # ',E,E)       # down arrow
g(0x1A, E,E,'  # ','####','  # ',E,E,E)           # right arrow
g(0x1B, E,E,' #  ','####',' #  ',E,E,E)           # left arrow
g(0x1E, E,E,' # ','###',E,E,E,E)                  # up triangle
g(0x1F, E,E,'###',' # ',E,E,E,E)                  # down triangle
g(0x07, E,E,' # ','###',' # ',E,E,E)              # bullet
g(0xF9, E,E,E,' # ',E,E,E,E)                      # middle dot
g(0xFA, E,E,E,' # ',E,E,E,E)
g(0xFE, E,E,'###','###','###',E,E,E)              # small square

# Shades and blocks.
g(0xB0, '#   ','  # ','#   ','  # ','#   ','  # ','#   ','  # ')
g(0xB1, '# # ',' # #','# # ',' # #','# # ',' # #','# # ',' # #')
g(0xB2, '### ','# ##','### ','# ##','### ','# ##','### ','# ##')
g(0xDB, '####','####','####','####','####','####','####','####')
g(0xDC, E,E,E,E,'####','####','####','####')
g(0xDD, '##  ','##  ','##  ','##  ','##  ','##  ','##  ','##  ')
g(0xDE, '  ##','  ##','  ##','  ##','  ##','  ##','  ##','  ##')
g(0xDF, '####','####','####','####',E,E,E,E)

# Box drawing: single lines on column 1 and row 3, double lines on
# columns 0 and 2 and rows 2 and 4. Each character is built from which
# of its four arms it has and whether each is single or double.
def box(up, down, left, right):
    # each arm: 0 none, 1 single, 2 double
    px = [[' '] * 4 for _ in range(8)]
    def setp(x, y):
        if 0 <= x < 4 and 0 <= y < 8: px[y][x] = '#'
    vcols = {1: [1], 2: [0, 2]}
    hrows = {1: [3], 2: [2, 4]}
    # vertical arms
    for arm, ys in ((up, range(0, 5)), (down, range(2, 8))):
        if arm:
            for x in vcols[arm]:
                for y in ys:
                    setp(x, y)
    for arm, xs in ((left, range(0, 3)), (right, range(0, 4))):
        if arm:
            for y in hrows[arm]:
                for x in xs:
                    setp(x, y)
    # trim the vertical arms to where the horizontal ones meet them
    if up and not down:
        lim = max(hrows.get(left or right, [3]))
        for x in vcols[up]:
            for y in range(lim + 1, 8): px[y][x] = ' '
    if down and not up:
        lim = min(hrows.get(left or right, [3]))
        for x in vcols[down]:
            for y in range(0, lim): px[y][x] = ' '
    if left and not right:
        lim = max(vcols.get(up or down, [1]))
        for y in hrows[left]:
            for x in range(lim + 1, 4): px[y][x] = ' '
    if right and not left:
        lim = min(vcols.get(up or down, [1]))
        for y in hrows[right]:
            for x in range(0, lim): px[y][x] = ' '
    return [''.join(r) for r in px]

BOX = {
    0xB3: (1, 1, 0, 0), 0xB4: (1, 1, 1, 0), 0xB5: (1, 1, 2, 0), 0xB6: (2, 2, 1, 0),
    0xB7: (0, 2, 1, 0), 0xB8: (0, 1, 2, 0), 0xB9: (2, 2, 2, 0), 0xBA: (2, 2, 0, 0),
    0xBB: (0, 2, 2, 0), 0xBC: (2, 0, 2, 0), 0xBD: (2, 0, 1, 0), 0xBE: (1, 0, 2, 0),
    0xBF: (0, 1, 1, 0), 0xC0: (1, 0, 0, 1), 0xC1: (1, 0, 1, 1), 0xC2: (0, 1, 1, 1),
    0xC3: (1, 1, 0, 1), 0xC4: (0, 0, 1, 1), 0xC5: (1, 1, 1, 1), 0xC6: (1, 1, 0, 2),
    0xC7: (2, 2, 0, 1), 0xC8: (2, 0, 0, 2), 0xC9: (0, 2, 0, 2), 0xCA: (2, 0, 2, 2),
    0xCB: (0, 2, 2, 2), 0xCC: (2, 2, 0, 2), 0xCD: (0, 0, 2, 2), 0xCE: (2, 2, 2, 2),
    0xCF: (1, 0, 2, 2), 0xD0: (2, 0, 1, 1), 0xD1: (0, 1, 2, 2), 0xD2: (0, 2, 1, 1),
    0xD3: (2, 0, 0, 1), 0xD4: (1, 0, 0, 2), 0xD5: (0, 1, 0, 2), 0xD6: (0, 2, 0, 1),
    0xD7: (2, 2, 1, 1), 0xD8: (1, 1, 2, 2), 0xD9: (1, 0, 1, 0), 0xDA: (0, 1, 0, 1),
}
for code, arms in BOX.items():
    g(code, *box(*arms))

MISSING = [E, '### ', '# # ', '# # ', '# # ', '### ', E, E]

def nibbles(rows):
    out = []
    for r in rows:
        v = 0
        for i, c in enumerate(r):
            if c == '#': v |= 0x8 >> i
        out.append(v)
    return out

def main():
    w = sys.stdout.write
    w('/* SPDX-License-Identifier: LGPL-2.1-or-later */\n')
    w('/* Generated by tools/zx/font4x8.py -- edit that, not this. */\n')
    w('#ifndef RP_ZX_FONT4X8_H\n#define RP_ZX_FONT4X8_H\n\n')
    w('/* 256 glyphs of eight rows, two rows a byte (the upper nibble the\n')
    w('   upper row), the pixels in each nibble left to right from bit 3. */\n')
    w('static const unsigned char zx_font4x8[256][4] = {\n')
    for code in range(256):
        n = nibbles(G.get(code, MISSING))
        b = [(n[i] << 4) | n[i + 1] for i in range(0, 8, 2)]
        w('    {0x%02X,0x%02X,0x%02X,0x%02X},%s\n' % (b[0], b[1], b[2], b[3],
          '  /* %02X %s */' % (code, repr(chr(code)) if 0x20 <= code < 0x7F else '') ))
    w('};\n\n#endif\n')

main()
