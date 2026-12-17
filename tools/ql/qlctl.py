#!/usr/bin/env python3
# SPDX-License-Identifier: LGPL-2.1-or-later
"""Drive sQLux from a script: its control channel (SQLUX_MCP_FD, the one
sQLux's own tools/sqlux-mcp.py uses), without a window.

    qlctl.py DIR SCRIPT -- SQLUX [ARGS...]

Starts SQLUX in DIR with SDL's dummy video driver, then runs SCRIPT, one
command a line:

    sleep SECONDS
    shot FILE.png               the QL's screen as sQLux draws it
    key NAME [MODS] [HOLD_MS]   an SDL key name (Return, F1, a, Left+Space);
                                MODS a comma list of alt, ctrl, shift, or -
    type TEXT                   plain text, a key a character; not "," or
                                "<", since sQLux's channel splits key
                                names at a comma
    mem ADDR LEN                prints the bytes, in hex
    waitmem ADDR HEXBYTES SECS  until memory at ADDR starts with HEXBYTES;
                                exits 3 if it never does
    find TEXT SECS              until TEXT is in the QL's RAM, once; later
                                addresses may be written @+N, N bytes past
                                its start (exits 3 if it never appears)
    gone TEXT SECS              until TEXT is nowhere in the QL's RAM (a
                                job's memory is cleared when it ends)
    quit

Exits 0 when the script has run, sQLux stopped after it."""
import os
import socket
import struct
import subprocess
import sys
import time
import zlib

KEY, MEMORY, SCREEN_MEMORY, SCREEN_IMAGE = range(1, 5)
MODS = {"alt": 1, "ctrl": 2, "shift": 4}
SHIFTED = {'"': "'", "_": "-", ":": ";", "(": "9", ")": "0", "!": "1",
           "$": "4", "%": "5", "&": "7", "*": "8", "+": "=", "<": ",",
           ">": ".", "?": "/", "@": "2"}
PLAIN = {" ": "Space"}


def receive(chan, n):
    buf = bytearray()
    while len(buf) < n:
        part = chan.recv(n - len(buf))
        if not part:
            raise ConnectionError("sQLux closed the channel")
        buf += part
    return bytes(buf)


def request(chan, op, a=0, b=0, key=b""):
    chan.sendall(struct.pack("!III64s", op, a, b, key))
    status, length = struct.unpack("!II", receive(chan, 8))
    data = receive(chan, length)
    if status:
        raise ValueError("sQLux refused request %d (status %d)" % (op, status))
    return data


def png(data):
    w, h = struct.unpack_from("!II", data)
    stride = w * 4
    rows = b"".join(b"\0" + data[8 + y * stride:8 + (y + 1) * stride] for y in range(h))

    def chunk(name, body):
        return struct.pack("!I", len(body)) + name + body + struct.pack("!I", zlib.crc32(name + body))
    return (b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack("!IIBBBBB", w, h, 8, 6, 0, 0, 0))
            + chunk(b"IDAT", zlib.compress(rows)) + chunk(b"IEND", b""))


def press(chan, name, mods=0, hold=80):
    try:
        request(chan, KEY, hold, mods, name.encode())
    except ValueError:
        raise ValueError("sQLux has no key %r" % name)


def main():
    d, script = sys.argv[1], sys.argv[2]
    cmd = sys.argv[sys.argv.index("--") + 1:]
    chan, child = socket.socketpair()
    env = dict(os.environ, SQLUX_MCP_FD=str(child.fileno()), SDL_VIDEODRIVER="dummy",
               SDL_AUDIODRIVER="dummy")
    proc = subprocess.Popen(cmd, cwd=d, env=env, pass_fds=(child.fileno(),),
                            stdin=subprocess.DEVNULL, stdout=subprocess.DEVNULL)
    child.close()
    chan.settimeout(20)
    rc = 0
    found = 0
    try:
        for line in open(script):
            words = line.split()
            if not words or words[0].startswith("#"):
                continue
            op = words[0]
            words = [w if not w.startswith("@+") else str(found + int(w[2:], 0)) for w in words]
            if op == "sleep":
                time.sleep(float(words[1]))
            elif op == "shot":
                for _ in range(20):
                    try:
                        open(words[1], "wb").write(png(request(chan, SCREEN_IMAGE)))
                        break
                    except ValueError:
                        time.sleep(0.5)
            elif op == "key":
                mods = 0
                if len(words) > 2 and words[2] != "-":
                    mods = sum(MODS[m] for m in words[2].split(","))
                press(chan, words[1], mods, int(words[3]) if len(words) > 3 else 80)
                time.sleep(0.05)
            elif op == "type":
                for ch in line.split(None, 1)[1].rstrip("\n"):
                    if ch in SHIFTED:
                        press(chan, SHIFTED[ch], MODS["shift"])
                    elif ch in PLAIN:
                        press(chan, PLAIN[ch])
                    elif ch.isupper():
                        press(chan, ch.lower(), MODS["shift"])
                    else:
                        press(chan, ch)
                    time.sleep(0.05)
            elif op == "find":
                want = words[1].encode()
                end = time.time() + float(words[2])
                found = None
                while found is None and time.time() < end:
                    hits = []
                    for base in range(0x28000, 0x1000000, 0x10000):
                        try:
                            block = request(chan, MEMORY, base, 0x10000)
                        except ValueError:
                            break
                        i = block.find(want)
                        while i >= 0:
                            hits.append(base + i)
                            i = block.find(want, i + 1)
                    if len(hits) == 1:
                        found = hits[0]
                    elif len(hits) > 1:
                        print("find: %s at %d places" % (words[1], len(hits)))
                        rc = 3
                        break
                    else:
                        time.sleep(0.5)
                if found is None:
                    if not rc:
                        print("find: %s never appeared" % words[1])
                    rc = 3
                    break
                print("find: %s at 0x%X" % (words[1], found))
            elif op == "gone":
                want = words[1].encode()
                end = time.time() + float(words[2])
                while True:
                    seen = False
                    for base in range(0x28000, 0x1000000, 0x10000):
                        try:
                            if want in request(chan, MEMORY, base, 0x10000):
                                seen = True
                                break
                        except ValueError:
                            break
                    if not seen:
                        break
                    if time.time() > end:
                        print("gone: %s is still there" % words[1])
                        rc = 3
                        break
                    time.sleep(0.5)
                if rc:
                    break
            elif op == "mem":
                print(request(chan, MEMORY, int(words[1], 0), int(words[2], 0)).hex())
            elif op == "waitmem":
                want = bytes.fromhex(words[2])
                end = time.time() + float(words[3])
                while True:
                    got = request(chan, MEMORY, int(words[1], 0), len(want))
                    if got == want:
                        break
                    if time.time() > end:
                        print("waitmem: %s at %s, not %s" % (got.hex(), words[1], words[2]))
                        rc = 3
                        break
                    time.sleep(0.5)
                if rc:
                    break
            elif op == "quit":
                break
    finally:
        chan.close()
        proc.terminate()
        try:
            proc.wait(timeout=5)
        except subprocess.TimeoutExpired:
            proc.kill()
    return rc


sys.exit(main())
