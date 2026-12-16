#!/usr/bin/env bash
# SPDX-License-Identifier: LGPL-2.1-or-later
# The Spectrum backend's gate: builds tests/zx_demo.c into a tape, runs it
# in Fuse on a 48K Spectrum under a private X display, and checks
#   - on each machine (ZX_MACHINES, by default 48 128 plus3),
#     the border is green (tests/conformance.c's checks passed; red is a
#     failure, anything else the demo never got that far),
#   - after ENTER, keys typed in Fuse come back as the scan codes and
#     shifts the backend promises (tcell_zx.c's table).
# Screenshots stay in build/zx/.
#
#   tools/zx/ci_zx.sh            (needs z88dk's zcc, fuse, Xvfb, xdotool,
#                                 ImageMagick)
set -u
here=$(cd "$(dirname "$0")/../.." && pwd)
out=$here/build/zx
mkdir -p "$out"
fail() { echo "ci_zx: FAIL: $*"; cleanup; exit 1; }

for tool in zcc fuse Xvfb xdotool; do
    command -v $tool >/dev/null 2>&1 || { echo "ci_zx: no $tool, skipped"; exit 0; }
done
IM=magick; command -v magick >/dev/null 2>&1 || IM=convert

# -- Build -----------------------------------------------------------------
# The stack just below the UDGs (z88dk otherwise keeps BASIC's, which the
# loader's CLEAR leaves just under the program), and the heap all that is
# between the program's end and 512 bytes under the stack.
( cd "$out" && zcc +zx -O3 --opt-code-size -vn \
    -pragma-define:REGISTER_SP=0xFF57 -pragma-define:CRT_STACK_SIZE=512 \
    -pragma-define:CRT_ORG_CODE=24200 \
    -I"$here/include" -I"$here/backends/textcell" -I"$here/backends/zx" -I"$here/tests" \
    "$here"/src/endian.c "$here"/src/utf8.c "$here"/src/monobits.c \
    "$here"/backends/textcell/*.c "$here"/backends/zx/*.c \
    "$here"/tests/conformance.c "$here"/tests/zx_demo.c \
    -o zxdemo -create-app -lesxdos -m ) > "$out/build.log" 2>&1 \
    || { cat "$out/build.log"; echo "ci_zx: FAIL: build"; exit 1; }
end=$(sed -n 's/^__BSS_END_tail *= \$\([0-9A-F]*\).*/\1/p' "$out/zxdemo.map")
echo "ci_zx: built zxdemo.tap, program and data end at 0x$end (stack at 0xFF57)"
[ $((16#$end)) -lt $((0xFF57 - 512 - 256)) ] || { echo "ci_zx: FAIL: no room left for the heap"; exit 1; }

run_machine() {
machine=$1
# -- A display of our own --------------------------------------------------
disp=""
for d in $(seq 160 199); do
    [ -e /tmp/.X11-unix/X$d ] || { disp=$d; break; }
done
[ -n "$disp" ] || { echo "ci_zx: FAIL: no free X display"; exit 1; }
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
fusehome=$out/fusehome
mkdir -p "$fusehome"
( cd "$out" && exec env -u WAYLAND_DISPLAY GDK_BACKEND=x11 SDL_VIDEODRIVER=x11 HOME="$fusehome" \
    DISPLAY=:$disp fuse --machine "$machine" --no-sound --traps --auto-load \
    --tape zxdemo.tap > "$out/fuse.log" 2>&1 ) &
fuse_pid=$!

shot() { DISPLAY=:$disp import -window root "$out/$machine-$1.png"; }
# The Spectrum's border, read from the screenshot: the pixel a few dots
# inside the emulator's display, left of the paper.
border() {
    shot "$1"
    $IM "$out/$machine-$1.png" -crop 1x1+20+300 -depth 8 txt:- | sed -n 's/.*#\([0-9A-F]\{6\}\).*/\1/p'
}

win=""
for _ in $(seq 100); do
    win=$(DISPLAY=:$disp xdotool search --onlyvisible --pid "$fuse_pid" 2>/dev/null | head -1)
    [ -n "$win" ] && break
    sleep 0.2
done
[ -n "$win" ] || fail "no Fuse window"

# The tape loads in a few seconds with traps; then the checks run.
colour=""
for _ in $(seq 60); do
    sleep 1
    colour=$(border boot)
    case $colour in 00C000|00C800|00CD00|00D700) break ;; C00000|C80000|CD0000|D70000) break ;; esac
done
case $colour in
    00C000|00C800|00CD00|00D700) echo "ci_zx: $machine: border green, conformance passed" ;;
    C00000|C80000|CD0000|D70000) fail "border red: a conformance check failed (build/zx/$machine-boot.png)" ;;
    *) fail "border $colour: the demo never finished its checks (build/zx/$machine-boot.png)" ;;
esac

# -- Keys --------------------------------------------------------------------
# The demo knows the keys below and what the backend must make of them; it
# turns the border cyan when every one came back as promised, magenta when
# one did not.
focused=""
for _ in $(seq 30); do
    DISPLAY=:$disp xdotool windowfocus --sync "$win" >/dev/null 2>&1
    focused=$(DISPLAY=:$disp xdotool getwindowfocus 2>/dev/null)
    [ "$focused" = "$win" ] && break
    sleep 0.2
done
[ "$focused" = "$win" ] || fail "could not give Fuse the keyboard"
# GTK takes keys only once the pointer has been in the window: a click
# on the Spectrum's screen, which Fuse ignores.
DISPLAY=:$disp xdotool mousemove --window "$win" 320 250 click 1 >/dev/null 2>&1
sleep 0.5
key() { DISPLAY=:$disp xdotool key --delay 150 "$@" 2>/dev/null; sleep 0.3; }
key Return
sleep 1
key a; key shift+a; key Left; key BackSpace; key ctrl+p
key shift+ctrl; key s
key shift+ctrl; key 1
key shift+ctrl; key shift+ctrl; key f
colour=""
for _ in $(seq 10); do
    sleep 0.5
    colour=$(border keys)
    case $colour in 00C0C0|00C8C8|00CDCD|00D7D7|C000C0|C800C8|CD00CD|D700D7) break ;; esac
done
$IM "$out/$machine-keys.png" -crop 512x32+64+404 -filter point -resize 200% "$out/$machine-keys_line.png" 2>/dev/null
case $colour in
    00C0C0|00C8C8|00CDCD|00D7D7) echo "ci_zx: $machine: border cyan, every key as promised" ;;
    C000C0|C800C8|CD00CD|D700D7) fail "border magenta: a key came back wrong (build/zx/$machine-keys_line.png)" ;;
    *) fail "border $colour: the demo did not see all the keys (build/zx/$machine-keys.png)" ;;
esac
cleanup
trap - EXIT
}

for machine in ${ZX_MACHINES:-48 128 plus3}; do
    run_machine "$machine"
done
echo "ci_zx: PASS"
