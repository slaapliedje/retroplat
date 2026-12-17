#!/usr/bin/env python3
# SPDX-License-Identifier: LGPL-2.1-or-later
"""A +3DOS BASIC program that loads a headerless binary and runs it:

    10 CLEAR ADDR-1
    20 LOAD "PATH_ON_CARD" CODE ADDR
    30 RANDOMIZE USR ADDR

    mkautoexec.py OUT PATH_ON_CARD ADDR

Saved as nextzxos/autoexec.bas on a Next's card, NextZXOS runs it at
start-up, which starts a test program with no keyboard in the way."""
import struct, sys
out, path, addr = sys.argv[1], sys.argv[2], int(sys.argv[3])
def num(n):
    return str(n).encode() + bytes([0x0E, 0, 0, n & 255, n >> 8, 0])
CLEAR, LOAD, CODE, RANDOMIZE, USR = 0xFD, 0xEF, 0xAF, 0xF9, 0xC0
lines = [
    (10, bytes([CLEAR]) + num(addr - 1)),
    (20, bytes([LOAD]) + b'"' + path.encode() + b'"' + bytes([CODE]) + num(addr)),
    (30, bytes([RANDOMIZE, USR]) + num(addr)),
]
prog = b''
for n, body in lines:
    body += b'\r'
    prog += struct.pack('>H', n) + struct.pack('<H', len(body)) + body
hdr = bytearray(128)
hdr[0:8] = b'PLUS3DOS'; hdr[8] = 0x1A; hdr[9] = 1; hdr[10] = 0
struct.pack_into('<I', hdr, 11, 128 + len(prog))
hdr[15] = 0                                   # a BASIC program
struct.pack_into('<HHH', hdr, 16, len(prog), 10, len(prog))
hdr[127] = sum(hdr[:127]) & 255
open(out, 'wb').write(bytes(hdr) + prog)
