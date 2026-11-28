#!/usr/bin/env python3
# SPDX-License-Identifier: LGPL-2.1-or-later
"""tools/dos_greek_glyphs.txt -> backends/dos/dos_codepages.h.

Run from retroplat's root:  python3 tools/make_dos_codepages.py

The DOS backend shows a script the PC's code page 437 has no room for by
loading the DOS code page made for it into the VGA or EGA font: 737 for
Greek. The header holds, for each such page, its upper half as Unicode
and, for each byte whose character differs from 437's, how to draw it
from what the machine already has: a character of the ROM's own 437
font (a Latin capital the same shape as the Greek one, or one of the
Greek letters 437 already carries), or a glyph drawn here, with an accent
over it or a capital squeezed a column narrower beside its tonos.

Only the drawings are this project's; every Latin shape is the machine's
own ROM, read at run time. Another script (866 for Cyrillic, 862 for
Hebrew) is another entry in PAGES and its glyphs in another .txt.
"""

import os
import sys
import unicodedata

HERE = os.path.dirname(os.path.abspath(__file__))
OUT = os.path.join(HERE, '..', 'backends', 'dos', 'dos_codepages.h')

# (code page, glyph source, bit in dos_codepages_need); 437 is the ROM's.
PAGES = [
    (737, 'dos_greek_glyphs.txt'),
]

# Greek capitals that are a Latin capital's shape; 'o' likewise.
LATIN = {
    'ALPHA': 'A', 'BETA': 'B', 'EPSILON': 'E', 'ZETA': 'Z', 'ETA': 'H',
    'IOTA': 'I', 'KAPPA': 'K', 'MU': 'M', 'NU': 'N', 'OMICRON': 'O',
    'RHO': 'P', 'TAU': 'T', 'UPSILON': 'Y', 'CHI': 'X',
}

ART = 1      # src is a glyph drawn here, not a ROM character
NARROW = 2   # squeezed a column narrower, its tonos beside it
NONE = 0xFF


def parse(path):
    glyphs, order, name = {}, [], None
    with open(path, encoding='utf-8') as f:
        for n, raw in enumerate(f, 1):
            line = raw.rstrip('\n')
            if not line or line.startswith('#'):
                if line.startswith('#') and set(line) <= set('#.') and len(line) == 8:
                    pass          # a row of eight full cells
                else:
                    continue
            if line.startswith('== '):
                name = line[3:].strip()
                if name in glyphs:
                    sys.exit('%s:%d: %s twice' % (path, n, name))
                glyphs[name] = []
                order.append(name)
                continue
            if name is None or len(line) != 8 or set(line) - set('#.'):
                sys.exit('%s:%d: not a glyph row: %r' % (path, n, line))
            glyphs[name].append(line)
    for name in order:
        if len(glyphs[name]) != 16:
            sys.exit('%s: %d rows, not 16' % (name, len(glyphs[name])))
    return glyphs, order


def rows16(lines):
    return [int(r.replace('#', '1').replace('.', '0'), 2) for r in lines]


def drop_one(rows):
    """The zone less one row: the one most like the row above it, the
    nearer the middle the better (a stroke's straight run, never its end)."""
    best = None
    mid = (len(rows) - 1) / 2.0
    for i in range(1, len(rows)):
        diff = bin(rows[i] ^ rows[i - 1]).count('1')
        key = (diff, abs(i - mid))
        if best is None or key < best[0]:
            best = (key, i)
    return rows[:best[1]] + rows[best[1] + 1:]


def rows14(r):
    """VGA's 16-row cell to the EGA's 14: lowercase from row 6, not 5,
    six rows of it, not seven; two of descender, not three."""
    top = [0] + r[0:2]             # rows 0-2: the gap above a capital, one deeper
    asc = r[2:5]                   # rows 3-5
    x = drop_one(r[5:12])          # rows 6-11
    desc = drop_one(r[12:15])      # rows 12-13
    out = top + asc + x + desc
    assert len(out) == 14
    return out


def art_name(u):
    name = unicodedata.name(chr(u))
    if not name.startswith('GREEK '):
        return None
    word = name.split()[-1].lower().replace('lamda', 'lambda')   # Unicode's spelling
    if 'FINAL SIGMA' in name:
        return 'finalsigma'
    return word.capitalize() if 'CAPITAL' in name else word


def recipe(u, rom437, glyphs, index):
    """How to draw Unicode u: (kind, src, over)."""
    if u in rom437:
        return (0, rom437[u], NONE)
    dec = unicodedata.decomposition(chr(u)).split()
    if dec and not dec[0].startswith('<'):
        base, marks = int(dec[0], 16), [int(m, 16) for m in dec[1:]]
        bdec = unicodedata.decomposition(chr(base)).split()
        if bdec and not bdec[0].startswith('<'):          # e.g. dialytika+tonos
            base, marks = int(bdec[0], 16), [int(m, 16) for m in bdec[1:]] + marks
        kind, src, _ = recipe(base, rom437, glyphs, index)
        capital = 'CAPITAL' in unicodedata.name(chr(base))
        if marks == [0x0301]:
            if capital:
                return (kind | NARROW, src, index['prefix_tonos'])
            return (kind, src, index['over_tonos'])
        if marks == [0x0308]:
            return (kind, src, index['over_dialytikacap' if capital else 'over_dialytika'])
        sys.exit('U+%04X: no way to draw %r' % (u, marks))
    name = unicodedata.name(chr(u))
    word = name.split()[-1]
    if name.startswith('GREEK ') and word in LATIN:
        latin = LATIN[word] if 'CAPITAL' in name else LATIN[word].lower()
        if 'SMALL' in name and word != 'OMICRON':
            latin = None                      # only omicron is the Latin small's shape
        if latin is not None:
            return (0, ord(latin), NONE)
    an = art_name(u)
    if an in index:
        return (ART, index[an], NONE)
    sys.exit('U+%04X %s: no glyph for it' % (u, name))


def main():
    hi437 = bytes(range(0x80, 0x100)).decode('cp437')
    rom437 = {ord(c): 0x80 + i for i, c in enumerate(hi437)}
    rom437.update({c: c for c in range(0x20, 0x7F)})
    # A few of 437's Greek-looking letters are the Greek ones: 437's
    # "sharp s" is the ROM's beta, its micro sign mu.
    rom437[0x03B2] = 0xE1
    rom437[0x03BC] = 0xE6

    lines = ['/* SPDX-License-Identifier: LGPL-2.1-or-later */',
             '/* Generated by tools/make_dos_codepages.py from tools/dos_*_glyphs.txt.',
             '   Do not edit; edit those and run it. Included by draw_dos.c alone. */',
             '#ifndef WP_DOS_CODEPAGES_H', '#define WP_DOS_CODEPAGES_H', '',
             '#define DOS_GLYPH_ART    %du  /* src: a glyph of dos_art16/14, not a ROM character */' % ART,
             '#define DOS_GLYPH_NARROW %du  /* a column narrower, `over` beside it */' % NARROW,
             '#define DOS_GLYPH_NONE   0x%02Xu' % NONE, '',
             'typedef struct {',
             '    u8 slot;   /* the byte in the code page */',
             '    u8 kind;   /* DOS_GLYPH_* bits */',
             '    u8 src;    /* a ROM (437) character, or a glyph of dos_art16/14 */',
             '    u8 over;   /* a glyph ORed over it, or DOS_GLYPH_NONE */',
             '} dos_glyph_recipe;', '']

    all_art, all_names = [], []
    pages_out = []
    for number, src in PAGES:
        glyphs, order = parse(os.path.join(HERE, src))
        index = {}
        for name in order:
            index[name] = len(all_art)
            all_art.append(rows16(glyphs[name]))
            all_names.append(name)
        hi = bytes(range(0x80, 0x100)).decode('cp%d' % number)
        recipes = []
        for i, c in enumerate(hi):
            u = ord(c)
            if hi437[i] == c:
                continue                       # the ROM's own character there
            kind, s, over = recipe(u, rom437, glyphs, index)
            recipes.append((0x80 + i, kind, s, over, u))
        pages_out.append((number, [ord(c) for c in hi], recipes))

    lines.append('#define DOS_ART_COUNT %d' % len(all_art))
    for h, conv in ((16, lambda r: r), (14, rows14)):
        lines.append('static const u8 dos_art%d[DOS_ART_COUNT][%d] = {' % (h, h))
        for name, r in zip(all_names, all_art):
            rr = conv(r)
            lines.append('    { %s },  /* %s */' % (', '.join('0x%02X' % b for b in rr), name))
        lines.append('};')
        lines.append('')

    for number, hi, recipes in pages_out:
        lines.append('static const u16 dos_cp%d_hi[128] = {' % number)
        for i in range(0, 128, 8):
            lines.append('    ' + ', '.join('0x%04X' % u for u in hi[i:i + 8]) + ',')
        lines[-1] = lines[-1].rstrip(',')
        lines.append('};')
        lines.append('static const dos_glyph_recipe dos_cp%d_recipes[%d] = {' % (number, len(recipes)))
        for slot, kind, s, over, u in recipes:
            lines.append('    { 0x%02X, %d, 0x%02X, 0x%02X },  /* U+%04X %s */'
                         % (slot, kind, s, over, u, unicodedata.name(chr(u)).lower()))
        lines.append('};')
        lines.append('')

    lines.append('typedef struct {')
    lines.append('    u16 number;')
    lines.append('    const u16 *hi;                     /* 0x80-0xFF as Unicode */')
    lines.append('    const dos_glyph_recipe *recipes;   /* where it differs from 437 */')
    lines.append('    u16 recipe_count;')
    lines.append('} dos_codepage;')
    lines.append('')
    lines.append('#define DOS_CODEPAGE_COUNT %d' % len(pages_out))
    lines.append('static const dos_codepage dos_codepages[DOS_CODEPAGE_COUNT] = {')
    for number, hi, recipes in pages_out:
        lines.append('    { %d, dos_cp%d_hi, dos_cp%d_recipes, %d },' % (number, number, number, len(recipes)))
    lines[-1] = lines[-1].rstrip(',')
    lines.append('};')
    lines.append('')
    lines.append('#endif /* WP_DOS_CODEPAGES_H */')
    with open(OUT, 'w', encoding='ascii') as f:
        f.write('\n'.join(lines) + '\n')
    print('wrote %s: %d glyphs, %s' % (os.path.relpath(OUT), len(all_art),
          ', '.join('cp%d %d recipes' % (n, len(r)) for n, _, r in pages_out)))


if __name__ == '__main__':
    main()
