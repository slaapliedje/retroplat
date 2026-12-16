#!/usr/bin/env python3
# SPDX-License-Identifier: LGPL-2.1-or-later
"""The far end of tests/zx_serial.c, over an emulator's serial FIFOs.

    serial_peer.py TO_SPECTRUM FROM_SPECTRUM ROUNDS [TIMEOUT]

Each round: waits for "RP?" and the round's digit, sends all 256 byte
values in order, then expects the same 256 back. Prints what happened;
exits 0 only when every round came back whole.

The FIFOs carry Fuse's Interface 1 encoding, not the bare line: a 0 byte
is sent and received as 0 '*', and 0 followed by anything else is Fuse's
own signalling (0 0 / 0 1: DTR off and on; 0 2 / 0 3: the Spectrum's CTS;
0 '?': a framing error), which this drops -- except a framing error,
which it counts as a wrong byte.
"""
import os
import select
import sys
import time


def main():
    to_zx = os.open(sys.argv[1], os.O_RDWR)
    from_zx = os.open(sys.argv[2], os.O_RDWR | os.O_NONBLOCK)
    rounds = int(sys.argv[3])
    limit = float(sys.argv[4]) if len(sys.argv) > 4 else 120.0
    deadline = time.time() + limit
    buf = b''
    escaped = False

    def decode(chunk):
        nonlocal escaped
        out = bytearray()
        for b in chunk:
            if escaped:
                escaped = False
                if b == ord('*'):
                    out.append(0)
                elif b == ord('?'):
                    out.append(0x100 - 1)   # stands for a damaged byte
                    print('serial_peer: Fuse saw a framing error')
            elif b == 0:
                escaped = True
            else:
                out.append(b)
        return bytes(out)

    def need(n):
        nonlocal buf
        while len(buf) < n:
            left = deadline - time.time()
            if left <= 0:
                return False
            r, _, _ = select.select([from_zx], [], [], min(left, 1.0))
            if r:
                try:
                    buf += decode(os.read(from_zx, 4096))
                except BlockingIOError:
                    pass
        return True

    def send(data):
        os.write(to_zx, bytes(data).replace(b'\0', b'\0*'))

    for rnd in range(1, rounds + 1):
        hello = b'RP?' + bytes([0x30 + rnd])
        if not need(4):
            print('serial_peer: round %d: no hello (got %r)' % (rnd, buf))
            return 1
        if buf[:4] != hello:
            print('serial_peer: round %d: hello was %r' % (rnd, buf[:16]))
            return 1
        buf = buf[4:]
        send(range(256))
        if not need(256):
            print('serial_peer: round %d: echo short, %d of 256 bytes' % (rnd, len(buf)))
            return 1
        echo, buf = buf[:256], buf[256:]
        if echo != bytes(range(256)):
            bad = next(i for i in range(256) if echo[i] != i)
            print('serial_peer: round %d: echo wrong from byte %d (%r)' % (rnd, bad, echo[bad:bad + 8]))
            return 1
        print('serial_peer: round %d: 256 bytes each way, whole' % rnd)
    return 0


sys.exit(main())
