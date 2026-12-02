#!/usr/bin/env python3
# SPDX-License-Identifier: LGPL-2.1-or-later
"""tools/dos_*_glyphs.txt -> backends/dos/dos_codepages.h.

Run from retroplat's root:  python3 tools/make_dos_codepages.py

The DOS backend shows a script the PC's code page 437 has no room for by
loading the DOS code page made for it into the VGA or EGA font: 737 for
Greek, 866 for Cyrillic. The header holds, for each such page, its upper half as Unicode
and, for each byte whose character differs from 437's, how to draw it
from what the machine already has: a character of the ROM's own 437
font (a Latin letter the same shape, or one of the Greek letters 437
already carries), or a glyph drawn here, with an accent over it or a
capital squeezed a column narrower beside its tonos.

Only the drawings are this project's; every Latin shape is the machine's
own ROM, read at run time. Another script (862 for Hebrew) is another
entry in PAGES and its glyphs in another .txt. The glyph names are one
namespace across the files, so a page may use another file's drawing
(866 takes 737's Pi, kappa and dialytika).
"""

import os
import sys
import unicodedata

HERE = os.path.dirname(os.path.abspath(__file__))
OUT = os.path.join(HERE, '..', 'backends', 'dos', 'dos_codepages.h')

# (code page, glyph source); 437 is the ROM's.
PAGES = [
    (737, 'dos_greek_glyphs.txt'),
    (866, 'dos_cyrillic_glyphs.txt'),
]

# Greek capitals that are a Latin capital's shape; 'o' likewise.
LATIN = {
    'ALPHA': 'A', 'BETA': 'B', 'EPSILON': 'E', 'ZETA': 'Z', 'ETA': 'H',
    'IOTA': 'I', 'KAPPA': 'K', 'MU': 'M', 'NU': 'N', 'OMICRON': 'O',
    'RHO': 'P', 'TAU': 'T', 'UPSILON': 'Y', 'CHI': 'X',
}

# Cyrillic letters that are a Latin letter's shape, capital and small.
CYR_LATIN = {
    0x0410: 'A', 0x0412: 'B', 0x0415: 'E', 0x041A: 'K', 0x041C: 'M',
    0x041D: 'H', 0x041E: 'O', 0x0420: 'P', 0x0421: 'C', 0x0422: 'T',
    0x0425: 'X', 0x0406: 'I',     # І: in no page, but Ї's base
    0x0430: 'a', 0x0435: 'e', 0x043E: 'o', 0x0440: 'p', 0x0441: 'c',
    0x0443: 'y', 0x0445: 'x',
}

# Cyrillic letters 437 has as an accented Latin one: ё ë, ї ï.
CYR_ROM = {0x0451: 0x00EB, 0x0457: 0x00EF}

# Cyrillic letters that are a Greek one's shape: Г Gamma (the ROM's), П Pi
# and к kappa (dos_greek_glyphs.txt's). Not Ф: the ROM's Phi is the
# mathematician's, lowercase high.
CYR_GREEK = {0x0413: 0x0393, 0x041F: 0x03A0, 0x043A: 0x03BA}

# Unicode's names for the Cyrillic letters drawn, to the glyphs' names
# (the small letter's; the capital's is it capitalised).
CYR_NAMES = {
    'BE': 'be', 'VE': 've', 'GHE': 'ghe', 'DE': 'de', 'ZHE': 'zhe',
    'ZE': 'ze', 'I': 'ii', 'EL': 'el', 'EM': 'em', 'EN': 'en', 'PE': 'pe',
    'TE': 'te', 'U': 'ucyr', 'EF': 'ef', 'TSE': 'tse', 'CHE': 'che',
    'SHA': 'sha', 'SHCHA': 'shcha', 'HARD SIGN': 'hard', 'YERU': 'yeru',
    'SOFT SIGN': 'soft', 'E': 'eh', 'YU': 'yu', 'YA': 'ya',
    'UKRAINIAN IE': 'ye',
}

# Symbols 437 lacks, drawn.
SYMBOLS = {0x2116: 'numerosign', 0x00A4: 'currency'}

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
    """The zone less one row: one whose pixels the rows either side of it
    still have (never a crossbar), then the one most like the row above
    it, the nearer the middle the better (a stroke's straight run, never
    its end)."""
    best = None
    mid = (len(rows) - 1) / 2.0
    for i in range(1, len(rows)):
        below = rows[i + 1] if i + 1 < len(rows) else 0
        lost = bin(rows[i] & ~(rows[i - 1] | below) & 0xFF).count('1')
        diff = bin(rows[i] ^ rows[i - 1]).count('1')
        key = (lost, diff, abs(i - mid))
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
    if u in SYMBOLS:
        return SYMBOLS[u]
    name = unicodedata.name(chr(u))
    if name.startswith('CYRILLIC '):
        for kind in ('CAPITAL', 'SMALL'):
            pre = 'CYRILLIC %s LETTER ' % kind
            if name.startswith(pre) and name[len(pre):] in CYR_NAMES:
                n = CYR_NAMES[name[len(pre):]]
                return n.capitalize() if kind == 'CAPITAL' else n
        return None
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
    if u in CYR_ROM:
        return (0, rom437[CYR_ROM[u]], NONE)
    dec = unicodedata.decomposition(chr(u)).split()
    if dec and not dec[0].startswith('<'):
        base, marks = int(dec[0], 16), [int(m, 16) for m in dec[1:]]
        bdec = unicodedata.decomposition(chr(base)).split()
        if bdec and not bdec[0].startswith('<'):          # e.g. dialytika+tonos
            base, marks = int(bdec[0], 16), [int(m, 16) for m in bdec[1:]] + marks
        capital = 'CAPITAL' in unicodedata.name(chr(base))
        kind, src, _ = recipe(base, rom437, glyphs, index)
        if marks == [0x0301]:
            if capital:
                return (kind | NARROW, src, index['prefix_tonos'])
            return (kind, src, index['over_tonos'])
        if marks == [0x0308]:
            return (kind, src, index['over_dialytikacap' if capital else 'over_dialytika'])
        if marks == [0x0306]:
            return (kind, src, index['over_brevecap' if capital else 'over_breve'])
        sys.exit('U+%04X: no way to draw %r' % (u, marks))
    if u in CYR_LATIN:
        return (0, ord(CYR_LATIN[u]), NONE)
    if u in CYR_GREEK:
        return recipe(CYR_GREEK[u], rom437, glyphs, index)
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

    all_art, all_names, index, glyphs = [], [], {}, {}
    for number, src in PAGES:
        g, order = parse(os.path.join(HERE, src))
        for name in order:
            if name in index:
                sys.exit('%s: %s is already %s\'s' % (src, name, all_names[index[name]]))
            index[name] = len(all_art)
            all_art.append(rows16(g[name]))
            all_names.append(name)
        glyphs.update(g)
    if len(all_art) > 0xFF:
        sys.exit('%d glyphs: a byte numbers 255 of them' % len(all_art))
    pages_out = []
    for number, src in PAGES:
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
