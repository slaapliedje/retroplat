#!/usr/bin/env python3
# SPDX-License-Identifier: LGPL-2.1-or-later
"""tools/greek_glyphs.txt + tools/cyrillic_glyphs.txt -> src/script_glyphs.c.

Run from retroplat's root:  python3 tools/make_script_glyphs.py

The tables are glyphrun.h's: the ST, the Amiga and the Mac draw the
scripts their fonts lack from them (src/glyphrun.c). Every script's
drawings go into one glyph table (a glyph number is a byte: 255 at most,
all scripts together) and every script's characters into one table by
Unicode, so a script added is a drawing file and a map below, and no
code. A map may use another script's glyphs (Cyrillic's Г is Greek's
Gamma). They hold, for each glyph,
its advance in source pixels and its rows at 8x16 (16 rows, row 0 the
cell's top) and 8x8 (9 rows, from the row above the cell), each row a
byte with bit 7 the leftmost pixel; and each script's characters as a
table from Unicode to what draws it: a character of the face in use (a
Latin letter the same shape, as Unicode), one of these glyphs, an
overlay drawn over it, a glyph drawn before it.
"""

import os
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
OUT = os.path.join(HERE, '..', 'src', 'script_glyphs.c')

# Unicode -> (base, overlay, prefix). base is a one-character string (a
# character of the face in use, as Unicode) or a glyph's name; overlay and
# prefix are glyph names or None.
L, G = 'latin', 'glyph'
GREEK = {
    0x0384: (G, 'tonos', None, None),
    0x0385: (G, 'dialytikatonos', None, None),
    0x0386: (L, 'A', None, 'tonos'),
    0x0387: (L, '\xb7', None, None),            # ano teleia: the middle dot
    0x0388: (L, 'E', None, 'tonos'),
    0x0389: (L, 'H', None, 'tonos'),
    0x038A: (L, 'I', None, 'tonos'),
    0x038C: (L, 'O', None, 'tonos'),
    0x038E: (L, 'Y', None, 'tonos'),
    0x038F: (G, 'Omega', None, 'tonos'),
    0x0390: (G, 'iota', 'over_dialytikatonos', None),
    0x0391: (L, 'A', None, None),
    0x0392: (L, 'B', None, None),
    0x0393: (G, 'Gamma', None, None),
    0x0394: (G, 'Delta', None, None),
    0x0395: (L, 'E', None, None),
    0x0396: (L, 'Z', None, None),
    0x0397: (L, 'H', None, None),
    0x0398: (G, 'Theta', None, None),
    0x0399: (L, 'I', None, None),
    0x039A: (L, 'K', None, None),
    0x039B: (G, 'Lambda', None, None),
    0x039C: (L, 'M', None, None),
    0x039D: (L, 'N', None, None),
    0x039E: (G, 'Xi', None, None),
    0x039F: (L, 'O', None, None),
    0x03A0: (G, 'Pi', None, None),
    0x03A1: (L, 'P', None, None),
    0x03A3: (G, 'Sigma', None, None),
    0x03A4: (L, 'T', None, None),
    0x03A5: (L, 'Y', None, None),
    0x03A6: (G, 'Phi', None, None),
    0x03A7: (L, 'X', None, None),
    0x03A8: (G, 'Psi', None, None),
    0x03A9: (G, 'Omega', None, None),
    0x03AA: (L, 'I', 'over_dialytikacap', None),
    0x03AB: (L, 'Y', 'over_dialytikacap', None),
    0x03AC: (G, 'alpha', 'over_tonos', None),
    0x03AD: (G, 'epsilon', 'over_tonos', None),
    0x03AE: (G, 'eta', 'over_tonos', None),
    0x03AF: (G, 'iota', 'over_tonos', None),
    0x03B0: (G, 'upsilon', 'over_dialytikatonos', None),
    0x03B1: (G, 'alpha', None, None),
    0x03B2: (G, 'beta', None, None),
    0x03B3: (G, 'gamma', None, None),
    0x03B4: (G, 'delta', None, None),
    0x03B5: (G, 'epsilon', None, None),
    0x03B6: (G, 'zeta', None, None),
    0x03B7: (G, 'eta', None, None),
    0x03B8: (G, 'theta', None, None),
    0x03B9: (G, 'iota', None, None),
    0x03BA: (G, 'kappa', None, None),
    0x03BB: (G, 'lambda', None, None),
    0x03BC: (G, 'mu', None, None),
    0x03BD: (G, 'nu', None, None),
    0x03BE: (G, 'xi', None, None),
    0x03BF: (L, 'o', None, None),
    0x03C0: (G, 'pi', None, None),
    0x03C1: (G, 'rho', None, None),
    0x03C2: (G, 'finalsigma', None, None),
    0x03C3: (G, 'sigma', None, None),
    0x03C4: (G, 'tau', None, None),
    0x03C5: (G, 'upsilon', None, None),
    0x03C6: (G, 'phi', None, None),
    0x03C7: (G, 'chi', None, None),
    0x03C8: (G, 'psi', None, None),
    0x03C9: (G, 'omega', None, None),
    0x03CA: (G, 'iota', 'over_dialytika', None),
    0x03CB: (G, 'upsilon', 'over_dialytika', None),
    0x03CC: (L, 'o', 'over_tonos', None),
    0x03CD: (G, 'upsilon', 'over_tonos', None),
    0x03CE: (G, 'omega', 'over_tonos', None),
    0x037E: (L, ';', None, None),               # the Greek question mark is a semicolon
    0x2126: (G, 'Omega', None, None),           # the ohm sign is Omega
}

CYRILLIC = {
    0x0400: (L, 'E', 'over_gravecap', None),
    0x0401: (L, 'E', 'over_dialytikacap', None),
    0x0402: (G, 'Dje', None, None),
    0x0403: (G, 'Gamma', 'over_acutecap', None),
    0x0404: (G, 'Ye', None, None),
    0x0405: (L, 'S', None, None),
    0x0406: (L, 'I', None, None),
    0x0407: (L, 'I', 'over_dialytikacap', None),
    0x0408: (L, 'J', None, None),
    0x0409: (G, 'Lje', None, None),
    0x040A: (G, 'Nje', None, None),
    0x040B: (G, 'Tshe', None, None),
    0x040C: (L, 'K', 'over_acutecap', None),
    0x040D: (G, 'Ii', 'over_gravecap', None),
    0x040E: (G, 'Ucyr', 'over_brevecap', None),
    0x040F: (G, 'Dzhe', None, None),
    0x0410: (L, 'A', None, None),
    0x0411: (G, 'Be', None, None),
    0x0412: (L, 'B', None, None),
    0x0413: (G, 'Gamma', None, None),
    0x0414: (G, 'De', None, None),
    0x0415: (L, 'E', None, None),
    0x0416: (G, 'Zhe', None, None),
    0x0417: (G, 'Ze', None, None),
    0x0418: (G, 'Ii', None, None),
    0x0419: (G, 'Ii', 'over_brevecap', None),
    0x041A: (L, 'K', None, None),
    0x041B: (G, 'El', None, None),
    0x041C: (L, 'M', None, None),
    0x041D: (L, 'H', None, None),
    0x041E: (L, 'O', None, None),
    0x041F: (G, 'Pi', None, None),
    0x0420: (L, 'P', None, None),
    0x0421: (L, 'C', None, None),
    0x0422: (L, 'T', None, None),
    0x0423: (G, 'Ucyr', None, None),
    0x0424: (G, 'Phi', None, None),
    0x0425: (L, 'X', None, None),
    0x0426: (G, 'Tse', None, None),
    0x0427: (G, 'Che', None, None),
    0x0428: (G, 'Sha', None, None),
    0x0429: (G, 'Shcha', None, None),
    0x042A: (G, 'Hard', None, None),
    0x042B: (G, 'Yeru', None, None),
    0x042C: (G, 'Soft', None, None),
    0x042D: (G, 'Eh', None, None),
    0x042E: (G, 'Yu', None, None),
    0x042F: (G, 'Ya', None, None),
    0x0430: (L, 'a', None, None),
    0x0431: (G, 'be', None, None),
    0x0432: (G, 've', None, None),
    0x0433: (G, 'ghe', None, None),
    0x0434: (G, 'de', None, None),
    0x0435: (L, 'e', None, None),
    0x0436: (G, 'zhe', None, None),
    0x0437: (G, 'ze', None, None),
    0x0438: (G, 'ii', None, None),
    0x0439: (G, 'ii', 'over_breve', None),
    0x043A: (G, 'kappa', None, None),
    0x043B: (G, 'el', None, None),
    0x043C: (G, 'em', None, None),
    0x043D: (G, 'en', None, None),
    0x043E: (L, 'o', None, None),
    0x043F: (G, 'pe', None, None),
    0x0440: (L, 'p', None, None),
    0x0441: (L, 'c', None, None),
    0x0442: (G, 'te', None, None),
    0x0443: (L, 'y', None, None),
    0x0444: (G, 'ef', None, None),
    0x0445: (L, 'x', None, None),
    0x0446: (G, 'tse', None, None),
    0x0447: (G, 'che', None, None),
    0x0448: (G, 'sha', None, None),
    0x0449: (G, 'shcha', None, None),
    0x044A: (G, 'hard', None, None),
    0x044B: (G, 'yeru', None, None),
    0x044C: (G, 'soft', None, None),
    0x044D: (G, 'eh', None, None),
    0x044E: (G, 'yu', None, None),
    0x044F: (G, 'ya', None, None),
    0x0450: (L, 'e', 'over_grave', None),
    0x0451: (L, 'e', 'over_dialytika', None),
    0x0452: (G, 'dje', None, None),
    0x0453: (G, 'ghe', 'over_tonos', None),
    0x0454: (G, 'ye', None, None),
    0x0455: (L, 's', None, None),
    0x0456: (L, 'i', None, None),
    0x0457: (G, 'dotlessi', 'over_dialytika', None),
    0x0458: (L, 'j', None, None),
    0x0459: (G, 'lje', None, None),
    0x045A: (G, 'nje', None, None),
    0x045B: (G, 'tshe', None, None),
    0x045C: (G, 'kappa', 'over_tonos', None),
    0x045D: (G, 'ii', 'over_grave', None),
    0x045E: (L, 'y', 'over_breve', None),
    0x045F: (G, 'dzhe', None, None),
    0x0490: (G, 'Gheup', None, None),
    0x0491: (G, 'gheup', None, None),
    0x2116: (G, 'numero', None, None),     # №
}

# Each script: its drawings and its map. Glyph names are one namespace.
SCRIPTS = (('greek_glyphs.txt', GREEK), ('cyrillic_glyphs.txt', CYRILLIC))


def parse(path):
    glyphs = {}
    order = []
    name = None
    block = None
    with open(path, encoding='utf-8') as f:
        for n, raw in enumerate(f, 1):
            line = raw.rstrip('\n')
            # A comment is "#" alone or "# text"; a glyph row never is.
            if not line or line == '#' or line.startswith('# '):
                continue
            if line.startswith('== '):
                name = line[3:].strip()
                if name in glyphs:
                    sys.exit('%s:%d: %s twice' % (path, n, name))
                glyphs[name] = {'16': [], '8': []}
                order.append(name)
                block = None
            elif line in ('16:', '8:'):
                block = line[:-1]
            else:
                if name is None or block is None or set(line) - set('#.'):
                    sys.exit('%s:%d: not a glyph row: %r' % (path, n, line))
                glyphs[name][block].append(line)
    for name in order:
        g = glyphs[name]
        if len(g['16']) != 16 or len(g['8']) != 9:
            sys.exit('%s: %d rows at 16 and %d at 8, not 16 and 9' % (name, len(g['16']), len(g['8'])))
        widths = set(len(r) for r in g['16'] + g['8'])
        if len(widths) != 1 or widths.pop() > 8:
            sys.exit('%s: rows of different widths, or wider than 8' % name)
    return glyphs, order


def byte(row):
    v = 0
    for i, c in enumerate(row):
        if c == '#':
            v |= 0x80 >> i
    return v


def main():
    glyphs, order, MAP = {}, [], {}
    for fname, smap in SCRIPTS:
        g1, o1 = parse(os.path.join(HERE, fname))
        for nm in o1:
            if nm in glyphs:
                sys.exit('%s: glyph %s is drawn in another script too' % (fname, nm))
        glyphs.update(g1)
        order += o1
        for cp in smap:
            if cp in MAP:
                sys.exit('U+%04X is in two scripts\' maps' % cp)
        MAP.update(smap)
    if len(order) > 255:
        sys.exit('%d glyphs: a glyph number is a byte' % len(order))
    used = set()
    for cp, (kind, base, over, pre) in MAP.items():
        for nm in ([base] if kind == G else []) + [over, pre]:
            if nm is not None:
                if nm not in glyphs:
                    sys.exit('U+%04X: no glyph %s' % (cp, nm))
                used.add(nm)
    unused = [nm for nm in order if nm not in used]
    if unused:
        sys.exit('drawn but never used: %s' % ', '.join(unused))
    index = {nm: i for i, nm in enumerate(order)}

    out = []
    out.append('/* SPDX-License-Identifier: LGPL-2.1-or-later */')
    out.append('/* GENERATED by tools/make_script_glyphs.py from tools/greek_glyphs.txt')
    out.append('   and tools/cyrillic_glyphs.txt; edit those and regenerate, not this.')
    out.append('   The tables of glyphrun.h. */')
    out.append('#include "glyphrun.h"')
    out.append('')
    out.append('/* Advance in source pixels; 0 for an overlay, which draws over the')
    out.append('   character before it. */')
    out.append('const u8 rp_gk_advance[%d] = {' % len(order))
    out.append('    ' + ', '.join(str(0 if nm.startswith('over_') else len(glyphs[nm]['16'][0])) for nm in order))
    out.append('};')
    out.append('')
    out.append('/* 8x16: row 0 the cell\'s top, the baseline row 13. */')
    out.append('const u8 rp_gk_rows16[%d][16] = {' % len(order))
    for nm in order:
        out.append('    { %s },   /* %s */' % (', '.join('0x%02X' % byte(r) for r in glyphs[nm]['16']), nm))
    out.append('};')
    out.append('')
    out.append('/* 8x8: from the row ABOVE the cell (-1), the baseline row 6. */')
    out.append('const u8 rp_gk_rows8[%d][9] = {' % len(order))
    for nm in order:
        out.append('    { %s },   /* %s */' % (', '.join('0x%02X' % byte(r) for r in glyphs[nm]['8']), nm))
    out.append('};')
    out.append('')
    out.append('/* What draws a character: base, a character of the face in use')
    out.append('   (Unicode), when glyph is 0; glyph, over and pre, a glyph number plus')
    out.append('   one, or 0. By cp, for a binary search. */')
    out.append('const u16 rp_gk_char_count = %d;' % len(MAP))
    out.append('const rp_gk_char rp_gk_chars[%d] = {' % len(MAP))
    for cp in sorted(MAP):
        kind, base, over, pre = MAP[cp]
        b = ord(base) if kind == L else 0
        gl = index[base] + 1 if kind == G else 0
        ov = index[over] + 1 if over else 0
        pr = index[pre] + 1 if pre else 0
        out.append('    { 0x%04X, 0x%04X, %2d, %2d, %2d, 0 },   /* %s */' % (cp, b, gl, ov, pr, chr(cp).encode('ascii', 'backslashreplace').decode()))
    out.append('};')
    with open(OUT, 'w', encoding='ascii') as f:
        f.write('\n'.join(out) + '\n')
    print('%s: %d glyphs, %d characters' % (os.path.relpath(OUT), len(order), len(MAP)))


if __name__ == '__main__':
    main()
