#!/usr/bin/env python3
# SPDX-License-Identifier: LGPL-2.1-or-later
"""Renders a Spectrum .scr (6912 bytes: bitmap, then attributes) as a PNG.

    scr2png.py SCREEN.scr OUT.png [SCALE]
"""
import sys
from PIL import Image

PAL = [(0, 0, 0), (0, 0, 0xD7), (0xD7, 0, 0), (0xD7, 0, 0xD7),
       (0, 0xD7, 0), (0, 0xD7, 0xD7), (0xD7, 0xD7, 0), (0xD7, 0xD7, 0xD7)]
BRIGHT = [(0, 0, 0), (0, 0, 0xFF), (0xFF, 0, 0), (0xFF, 0, 0xFF),
          (0, 0xFF, 0), (0, 0xFF, 0xFF), (0xFF, 0xFF, 0), (0xFF, 0xFF, 0xFF)]


def main():
    data = open(sys.argv[1], 'rb').read()
    scale = int(sys.argv[3]) if len(sys.argv) > 3 else 3
    img = Image.new('RGB', (256, 192))
    px = img.load()
    for y in range(192):
        base = ((y & 0xC0) << 5) | ((y & 7) << 8) | ((y & 0x38) << 2)
        for xb in range(32):
            b = data[base + xb]
            a = data[6144 + (y >> 3) * 32 + xb]
            pal = BRIGHT if a & 0x40 else PAL
            ink, paper = pal[a & 7], pal[(a >> 3) & 7]
            for bit in range(8):
                px[xb * 8 + bit, y] = ink if b & (0x80 >> bit) else paper
    img.resize((256 * scale, 192 * scale), Image.NEAREST).save(sys.argv[2])


main()
