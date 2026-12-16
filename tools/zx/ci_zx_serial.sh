#!/usr/bin/env bash
# SPDX-License-Identifier: LGPL-2.1-or-later
# The Spectrum backend's serial link: tests/zx_serial.c built for the
# Interface 1 (RP_ZX_SERIAL=1, z88dk's rs232if1), run in Fuse on a 48K
# with an Interface 1 whose RS-232 lines are two FIFOs, and
# tools/zx/serial_peer.py at their far end. At 9600 baud, then at each
# faster rate the backend lists, the Spectrum sends a hello, takes all
# 256 byte values and sends them back; the peer checks each round, and the
# Spectrum's border turns green when it agrees.
#
# Fuse moves bytes, not timed bits, so this proves the byte routines, the
# handshake and the backend's buffering and timeouts, not that a rate is
# timed right; that wants a real cable. The 128's RS232/MIDI socket
# (RP_ZX_SERIAL=2) is compiled by make check-zx but not run: no emulator
# here gives it a far end.
#
#   tools/zx/ci_zx_serial.sh     (needs z88dk's zcc, fuse, Xvfb, python3)
set -u
here=$(cd "$(dirname "$0")/../.." && pwd)
out=$here/build/zx-serial
rm -rf "${out:?}"
mkdir -p "$out"
fail() { echo "ci_zx_serial: FAIL: $*"; exit 1; }
for tool in zcc fuse Xvfb python3; do
    command -v $tool >/dev/null 2>&1 || { echo "ci_zx_serial: no $tool, skipped"; exit 0; }
done
IM=magick; command -v magick >/dev/null 2>&1 || IM=convert
[ -f /usr/share/fuse/if1-2.rom ] || [ -f /usr/local/share/fuse/if1-2.rom ] \
    || { echo "ci_zx_serial: no Interface 1 ROM for Fuse, skipped"; exit 0; }

( cd "$out" && zcc +zx -O3 --opt-code-size -vn -DRP_ZX_SERIAL=1 \
    -pragma-define:REGISTER_SP=0xFF57 -pragma-define:CRT_STACK_SIZE=512 \
    -pragma-define:CRT_ORG_CODE=24200 \
    -I"$here/include" -I"$here/backends/textcell" -I"$here/backends/zx" \
    "$here"/src/endian.c "$here"/src/utf8.c "$here"/src/monobits.c \
    "$here"/backends/textcell/*.c "$here"/backends/zx/*.c "$here"/tests/zx_serial.c \
    -o zxserial -create-app -lrs232if1 -lesxdos -m ) > "$out/build.log" 2>&1 \
    || { cat "$out/build.log"; fail "build"; }
echo "ci_zx_serial: built zxserial.tap (Interface 1)"
mkfifo "$out/to_zx" "$out/from_zx"

disp=""
for d in $(seq 160 199); do
    [ -e /tmp/.X11-unix/X$d ] || { disp=$d; break; }
done
[ -n "$disp" ] || fail "no free X display"
xvfb_pid=""; fuse_pid=""
cleanup() {
    [ -n "$fuse_pid" ] && kill "$fuse_pid" 2>/dev/null
    [ -n "$xvfb_pid" ] && kill "$xvfb_pid" 2>/dev/null
}
trap cleanup EXIT
Xvfb :$disp -screen 0 800x600x24 >/dev/null 2>&1 &
xvfb_pid=$!
for _ in $(seq 50); do [ -e /tmp/.X11-unix/X$disp ] && break; sleep 0.1; done

# Fuse is GTK: without these it opens on the user's Wayland desktop.
mkdir -p "$out/fusehome"
( cd "$out" && exec env -u WAYLAND_DISPLAY GDK_BACKEND=x11 HOME="$out/fusehome" \
    DISPLAY=:$disp fuse --machine 48 --no-sound --traps --auto-load \
    --interface1 --no-rs232-handshake \
    --rs232-rx "$out/to_zx" --rs232-tx "$out/from_zx" \
    --tape zxserial.tap > "$out/fuse.log" 2>&1 ) &
fuse_pid=$!

# Two rounds: 9600, then 19200, the one faster rate the Interface 1 lists.
python3 -I "$here/tools/zx/serial_peer.py" "$out/to_zx" "$out/from_zx" 2 120
peer=$?
sleep 2
DISPLAY=:$disp import -window root "$out/screen.png"
colour=$($IM "$out/screen.png" -crop 1x1+20+300 -depth 8 txt:- | sed -n 's/.*#\([0-9A-F]\{6\}\).*/\1/p')
[ $peer -eq 0 ] || fail "the far end did not get every round back whole (build/zx-serial/screen.png)"
case $colour in
    00C000|00C800|00CD00|00D700) echo "ci_zx_serial: border green, the Spectrum agrees" ;;
    *) fail "border $colour, not green: the Spectrum saw a problem (build/zx-serial/screen.png)" ;;
esac
echo "ci_zx_serial: PASS"
