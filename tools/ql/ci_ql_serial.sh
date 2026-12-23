#!/usr/bin/env bash
# SPDX-License-Identifier: LGPL-2.1-or-later
# The QL's serial link: builds tests/ql_serial.c with C68, runs it in
# sQLux with SER1 on one end of a pseudo-terminal pair (socat) and
# tools/zx/serial_peer_tty.py on the other, and checks that every round
# came back whole at each rate (9600, 4800, 2400, 1200), from both the
# QL's memory and the peer. A pty passes bytes at once, so this proves
# the data path, the rate changes and the raw channel, not the line
# timing; that needs a real QL and cable.
#
#   tools/ql/ci_ql_serial.sh   (as ci_ql.sh, and socat)
# The emulators draw on this gate's own Xvfb: SDL prefers Wayland when the
# session has one, and then MAME opens on the desktop, unseen, and idles
# until the timeout (2026-12-22).
unset WAYLAND_DISPLAY
export SDL_VIDEODRIVER=x11

set -u
here=$(cd "$(dirname "$0")/../.." && pwd)
out=$here/build/ql
mkdir -p "$out"
[ -n "${XTC68:-}" ] && PATH=$XTC68/bin:$PATH
SQLUX=${SQLUX:-$(command -v sqlux || true)}
command -v qcc >/dev/null 2>&1 || { echo "ci_ql_serial: no qcc (xtc68), skipped"; exit 0; }
[ -n "$SQLUX" ] && [ -x "$SQLUX" ] || { echo "ci_ql_serial: no sQLux, skipped"; exit 0; }
command -v socat >/dev/null 2>&1 || { echo "ci_ql_serial: no socat, skipped"; exit 0; }
romdir=${SQLUX_ROMS:-$(dirname "$SQLUX")/../roms}

( cd "$out" && qcc -O -I"$here/include" -I"$here/backends/textcell" -I"$here/backends/zx" \
    -I"$here/backends/ql" -I"$here/tests" -o qlserial \
    "$here"/src/endian.c "$here"/src/utf8.c "$here"/src/monobits.c \
    "$here"/backends/textcell/*.c "$here"/backends/ql/*.c "$here"/tests/ql_serial.c ) \
    > "$out/serial-build.log" 2>&1 && [ -s "$out/qlserial" ] \
    || { cat "$out/serial-build.log"; echo "ci_ql_serial: FAIL: build"; exit 1; }

run=$out/serial-run
rm -rf "$run"
mkdir -p "$run/win1"
cp "$out/qlserial" "$run/win1/qlserial"
socat pty,raw,echo=0,link="$run/ql-end" pty,raw,echo=0,link="$run/peer-end" 2>/dev/null &
socat_pid=$!
peer_pid=""
cleanup() {
    [ -n "$peer_pid" ] && kill "$peer_pid" 2>/dev/null
    kill "$socat_pid" 2>/dev/null
}
trap cleanup EXIT
for _ in $(seq 50); do [ -e "$run/ql-end" ] && [ -e "$run/peer-end" ] && break; sleep 0.1; done
[ -e "$run/ql-end" ] || { echo "ci_ql_serial: FAIL: socat made no pty"; exit 1; }

python3 -I "$here/tools/zx/serial_peer_tty.py" "$run/peer-end" 9600,4800,2400,1200 120 \
    > "$out/serial-peer.log" 2>&1 &
peer_pid=$!

cat > "$run/sqlux.ini" <<INI
SYSROM = Minerva_1.98a1.bin
ROMDIR = $romdir/
RAMTOP = 640
FAST_STARTUP = 1
SKIP_BOOT = 1
DEVICE = WIN1,$run/win1/,qdos-like
SER1 = $run/ql-end
INI
cat > "$run/script.txt" <<SCRIPT
sleep 4
type exec_w win1_qlserial
key Return
find RPQLSERL 30
waitmem @+8 02 150
shot $out/ql-serial.png
key Return
gone RPQLSERL 30
quit
SCRIPT
timeout 300 python3 -I "$here/tools/ql/qlctl.py" "$run" "$run/script.txt" -- \
    "$SQLUX" -f "$run/sqlux.ini" > "$out/serial-run.log" 2>&1
rc=$?
cat "$out/serial-run.log"
wait "$peer_pid"; prc=$?; peer_pid=""
cat "$out/serial-peer.log"
[ $rc -eq 0 ] || { echo "ci_ql_serial: FAIL: the QL side (bytes after RPQLSERL: stage, round, step)"; exit 1; }
[ $prc -eq 0 ] || { echo "ci_ql_serial: FAIL: the peer"; exit 1; }
echo "ci_ql_serial: PASS"
