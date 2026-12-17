#!/usr/bin/env python3
# SPDX-License-Identifier: LGPL-2.1-or-later
"""A small client for ZEsarUX's remote protocol (ZRCP), for the gates.

    zrcp.py PORT COMMAND...     sends each COMMAND, prints each answer

Waits up to 30 seconds for the emulator to start listening. Each answer
is printed on its own, followed by a line holding only '---'.
"""
import socket
import sys
import time

# The prompt is 'command> ', or 'command@cpu-step> ' while the CPU is
# stopped; both end so.
PROMPT = b'> '


def connect(port):
    deadline = time.time() + 30
    while True:
        try:
            s = socket.create_connection(('127.0.0.1', port), timeout=5)
            break
        except OSError:
            if time.time() > deadline:
                raise
            time.sleep(0.3)
    read_to_prompt(s)
    return s


def read_to_prompt(s):
    buf = b''
    deadline = time.time() + 30
    while not buf.endswith(PROMPT):
        if time.time() > deadline:
            break
        try:
            chunk = s.recv(4096)
        except socket.timeout:
            continue
        if not chunk:
            break
        buf += chunk
    return buf[:-len(PROMPT)] if buf.endswith(PROMPT) else buf


def main():
    port = int(sys.argv[1])
    s = connect(port)
    for cmd in sys.argv[2:]:
        s.sendall(cmd.encode() + b'\n')
        if cmd.strip() in ('exit-emulator', 'quit'):
            print('---')
            break
        out = read_to_prompt(s)
        sys.stdout.write(out.decode('latin-1').strip() + '\n---\n')
    s.close()


if __name__ == '__main__':
    main()
