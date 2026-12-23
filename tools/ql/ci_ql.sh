#!/usr/bin/env bash
# SPDX-License-Identifier: LGPL-2.1-or-later
# The QL backend's gate: builds tests/ql_demo.c with C68 (xtc68), runs it
# in sQLux with no window (tools/ql/qlctl.py drives sQLux's control
# channel), and checks from the QL's memory that
#   - the file and clipboard checks of tests/conformance.c all passed,
#   - after ENTER, keys typed come back as the scan codes and shifts the
#     backend promises (tcell_ql.c's table),
#   - ESC ends the program (its memory is given back);
# then that the demo's file is on the host, byte for byte. Screenshots
# stay in build/ql/.
#
#   tools/ql/ci_ql.sh   (needs xtc68's qcc, with C68's runtime, on PATH or
#                        under XTC68; sQLux on PATH or as SQLUX, with its
#                        roms/ beside its build/)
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
command -v qcc >/dev/null 2>&1 || { echo "ci_ql: no qcc (xtc68), skipped"; exit 0; }
[ -n "$SQLUX" ] && [ -x "$SQLUX" ] || { echo "ci_ql: no sQLux, skipped"; exit 0; }
romdir=${SQLUX_ROMS:-$(dirname "$SQLUX")/../roms}
[ -f "$romdir/Minerva_1.98a1.bin" ] || { echo "ci_ql: FAIL: no Minerva ROM in $romdir"; exit 1; }

# -- Build -----------------------------------------------------------------
( cd "$out" && qcc -O -I"$here/include" -I"$here/backends/textcell" -I"$here/backends/zx" \
    -I"$here/backends/ql" -I"$here/tests" -o qldemo \
    "$here"/src/endian.c "$here"/src/utf8.c "$here"/src/monobits.c \
    "$here"/backends/textcell/*.c "$here"/backends/ql/*.c \
    "$here"/tests/conformance.c "$here"/tests/ql_demo.c ) > "$out/build.log" 2>&1 \
    || { cat "$out/build.log"; echo "ci_ql: FAIL: build"; exit 1; }
[ -s "$out/qldemo" ] || { cat "$out/build.log"; echo "ci_ql: FAIL: build"; exit 1; }
echo "ci_ql: built qldemo, $(stat -c %s "$out/qldemo") bytes"

# -- A QL with a host folder as WIN1 ----------------------------------------
run=$out/run
rm -rf "$run"
mkdir -p "$run/win1"
cp "$out/qldemo" "$run/win1/qldemo"
cat > "$run/sqlux.ini" <<INI
SYSROM = Minerva_1.98a1.bin
ROMDIR = $romdir/
RAMTOP = 640
FAST_STARTUP = 1
SKIP_BOOT = 1
DEVICE = WIN1,$run/win1/,qdos-like
INI
cat > "$run/script.txt" <<SCRIPT
sleep 4
type exec_w win1_qldemo
key Return
find RPQLDEMO 30
waitmem @+8 0200 120
shot $out/ql-checks.png
key Return
sleep 1
type a
type A
key Left
key Backspace
type "
key s ctrl
key F1
key f alt
key Home
key PageDown
key \`
waitmem @+8 030000 30
shot $out/ql-keys.png
key Escape
gone RPQLDEMO 30
sleep 1
shot $out/ql-ended.png
quit
SCRIPT
timeout 400 python3 -I "$here/tools/ql/qlctl.py" "$run" "$run/script.txt" -- \
    "$SQLUX" -f "$run/sqlux.ini" > "$out/run.log" 2>&1
rc=$?
cat "$out/run.log"
[ $rc -eq 0 ] || { echo "ci_ql: FAIL: the run stopped (see above; screenshots in $out)"; exit 1; }

want=$(printf 'retroplat on QDOS\r\n' | od -An -tx1 | tr -d ' \n')
got=$(od -An -tx1 "$run/win1/rpdemo.txt" 2>/dev/null | tr -d ' \n')
[ "$got" = "$want" ] || { echo "ci_ql: FAIL: rpdemo.txt is '$got', not '$want'"; exit 1; }
[ -e "$run/win1/RPCONF.TMP" ] || [ -e "$run/win1/RPNONE.TMP" ] && { echo "ci_ql: FAIL: the checks left a file behind"; exit 1; }
echo "ci_ql: PASS"
