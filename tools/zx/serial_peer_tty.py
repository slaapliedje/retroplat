#!/usr/bin/env python3
# SPDX-License-Identifier: LGPL-2.1-or-later
"""The far end of tests/zx_serial.c, over a real serial line.

    serial_peer_tty.py DEVICE RATES [TIMEOUT]

RATES is the rate of each round in order, comma-separated, as the
Spectrum will use them (e.g. 9600,115200,57600,38400,19200 for the Next).
Each round: waits for "RP?" and the round's digit, sends all 256 byte
values in order, expects the same 256 back, then moves the line to the
next round's rate. The program waits a moment after changing its own rate
before it speaks, which leaves this time to follow. Exits 0 only when
every round came back whole. Python's standard library only, so it runs
on a MiSTer.
"""
import os
import select
import sys
import termios
import time

SPEEDS = {r: getattr(termios, 'B%d' % r) for r in
          (1200, 2400, 4800, 9600, 19200, 38400, 57600, 115200, 230400)}


def set_rate(fd, rate):
    a = termios.tcgetattr(fd)
    a[0] = 0                                  # iflag: raw, no flow control
    a[1] = 0                                  # oflag
    a[2] = termios.CS8 | termios.CREAD | termios.CLOCAL
    a[3] = 0                                  # lflag
    a[4] = a[5] = SPEEDS[rate]
    a[6][termios.VMIN] = 0
    a[6][termios.VTIME] = 0
    termios.tcsetattr(fd, termios.TCSANOW, a)


def main():
    fd = os.open(sys.argv[1], os.O_RDWR | os.O_NOCTTY | os.O_NONBLOCK)
    rates = [int(r) for r in sys.argv[2].split(',')]
    limit = float(sys.argv[3]) if len(sys.argv) > 3 else 300.0
    deadline = time.time() + limit
    set_rate(fd, rates[0])
    termios.tcflush(fd, termios.TCIOFLUSH)
    buf = b''

    def need(n):
        nonlocal buf
        while len(buf) < n:
            left = deadline - time.time()
            if left <= 0:
                return False
            r, _, _ = select.select([fd], [], [], min(left, 1.0))
            if r:
                try:
                    buf += os.read(fd, 4096)
                except BlockingIOError:
                    pass
        return True

    for rnd, rate in enumerate(rates, 1):
        hello = b'RP?' + bytes([0x30 + rnd])
        if not need(4):
            print('serial_peer_tty: round %d at %d: no hello (got %r)' % (rnd, rate, buf))
            return 1
        at = buf.find(hello)
        if at < 0:
            print('serial_peer_tty: round %d at %d: hello was %r' % (rnd, rate, buf[:16]))
            return 1
        if at > 0:
            print('serial_peer_tty: round %d: %d stray byte(s) before the hello' % (rnd, at))
        buf = buf[at + 4:]
        os.write(fd, bytes(range(256)))
        if not need(256):
            print('serial_peer_tty: round %d at %d: echo short, %d of 256 bytes' % (rnd, rate, len(buf)))
            return 1
        echo, buf = buf[:256], buf[256:]
        if echo != bytes(range(256)):
            bad = next(i for i in range(256) if echo[i] != i)
            print('serial_peer_tty: round %d at %d: echo wrong from byte %d (%r)'
                  % (rnd, rate, bad, echo[bad:bad + 8]))
            return 1
        print('serial_peer_tty: round %d at %d baud: 256 bytes each way, whole' % (rnd, rate))
        if rnd < len(rates):
            termios.tcdrain(fd)
            set_rate(fd, rates[rnd])
    return 0


sys.exit(main())
