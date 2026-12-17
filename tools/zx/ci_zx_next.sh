#!/usr/bin/env bash
# SPDX-License-Identifier: LGPL-2.1-or-later
# The Spectrum backend built for the Spectrum Next (RP_ZX_NEXT: the
# 80-column tilemap screen), run in ZEsarUX's Next. tests/zx_demo.c is
# loaded into the Next's memory over ZEsarUX's remote protocol and
# started there; the gate then reads the demo's result block from memory:
#   - the clipboard conformance checks passed,
#   - the keys it types (Caps Shift, Symbol Shift and EXTEND MODE
#     combinations, as in ci_zx.sh) all came back as tcell_zx.c promises.
# Screenshots of the 80-column screen are kept in build/zx-next/.
#
# Not files: ZEsarUX's Next does not boot esxDOS on a DivMMC (it stops at
# the first interrupt), and NextZXOS answers the same esxDOS calls that
# ci_zx_esxdos.sh checks on a 48K.
#
#   tools/zx/ci_zx_next.sh     ZESARUX=/path/to/zesarux if it is not on
#                              PATH. Needs z88dk's zcc, python3, Xvfb and
#                              ImageMagick.
set -u
here=$(cd "$(dirname "$0")/../.." && pwd)
out=$here/build/zx-next
zesarux=${ZESARUX:-$(command -v zesarux 2>/dev/null)}
command -v zcc >/dev/null 2>&1 || { echo "ci_zx_next: no zcc, skipped"; exit 0; }
[ -n "$zesarux" ] && [ -x "$zesarux" ] || { echo "ci_zx_next: no ZEsarUX (set ZESARUX), skipped"; exit 0; }
for tool in Xvfb python3; do
    command -v $tool >/dev/null 2>&1 || { echo "ci_zx_next: no $tool, skipped"; exit 0; }
done
IM=magick; command -v magick >/dev/null 2>&1 || IM=convert
rm -rf "${out:?}"
mkdir -p "$out"
fail() { echo "ci_zx_next: FAIL: $*"; exit 1; }

( cd "$out" && zcc +zx -O3 --opt-code-size -vn -DRP_ZX_NEXT \
    -pragma-define:REGISTER_SP=0xFF57 -pragma-define:CRT_STACK_SIZE=512 \
    -pragma-define:CRT_ORG_CODE=24200 \
    -I"$here/include" -I"$here/backends/textcell" -I"$here/backends/zx" -I"$here/tests" \
    "$here"/src/endian.c "$here"/src/utf8.c "$here"/src/monobits.c \
    "$here"/backends/textcell/*.c "$here"/backends/zx/*.c \
    "$here"/tests/conformance.c "$here"/tests/zx_demo.c \
    -o nxdemo -create-app -lesxdos -m ) > "$out/build.log" 2>&1 \
    || { cat "$out/build.log"; fail "build"; }
addr=$(sed -n 's/^_zx_demo_result *= \$\([0-9A-F]*\).*/\1/p' "$out/nxdemo.map")
[ -n "$addr" ] || fail "no _zx_demo_result in the map"
echo "ci_zx_next: built (RP_ZX_NEXT), result block at 0x$addr"

port=""
for p in $(seq 10070 10099); do
    (exec 3<>/dev/tcp/127.0.0.1/$p) 2>/dev/null || { port=$p; break; }
done
[ -n "$port" ] || fail "no free port for ZEsarUX's remote protocol"
disp=""
for d in $(seq 160 199); do
    [ -e /tmp/.X11-unix/X$d ] || { disp=$d; break; }
done
[ -n "$disp" ] || fail "no free X display"
xvfb_pid=""; zpid=""
cleanup() {
    [ -n "$zpid" ] && kill "$zpid" 2>/dev/null
    [ -n "$xvfb_pid" ] && kill "$xvfb_pid" 2>/dev/null
}
trap cleanup EXIT
Xvfb :$disp -screen 0 1024x768x24 >/dev/null 2>&1 &
xvfb_pid=$!
for _ in $(seq 50); do [ -e /tmp/.X11-unix/X$disp ] && break; sleep 0.1; done

# The Next booted straight into its 48K ROM with its own features on
# (--tbblue-fast-boot-mode).
( cd "$(dirname "$zesarux")" && exec env DISPLAY=:$disp "$zesarux" --noconfigfile \
    --nowelcomemessage --vo xwindows --zoom 1 --ao null \
    --machine TBBlue --tbblue-fast-boot-mode \
    --enable-remoteprotocol --remoteprotocol-port "$port" ) > "$out/zesarux.log" 2>&1 &
zpid=$!
zrcp() { timeout 30 python3 -I "$here/tools/zx/zrcp.py" "$port" "$@"; }

# Wait for BASIC: until the ROM has finished starting
# (interrupt mode 1, IY on the system variables) the frame clock does not
# tick. Then into memory with the CPU stopped, and from the program's
# start.
ready=""
for _ in $(seq 60); do
    sleep 1
    regs=$(zrcp get-registers 2>/dev/null | head -1)
    case $regs in *IY=5c3a*IM1*) ready=1; break ;; esac
done
[ -n "$ready" ] || fail "the Next never reached BASIC (registers: ${regs:-none})"
sleep 2
zrcp "enter-cpu-step" "load-binary $out/nxdemo 24200 0" "set-register PC=24200" \
     "exit-cpu-step" > "$out/load.log" 2>&1 || fail "loading over the remote protocol"

block() { zrcp "read-memory $((16#$addr)) 5" 2>/dev/null | head -1; }
stage=0
for _ in $(seq 120); do
    sleep 1
    kill -0 $zpid 2>/dev/null || fail "ZEsarUX stopped (build/zx-next/zesarux.log)"
    line=$(block)
    case $line in 5250*) stage=$((16#${line:4:2})); [ $stage -ge 2 ] && break ;; esac
done
DISPLAY=:$disp import -window root "$out/screen.png"
[ $stage -ge 2 ] || fail "the demo never finished its checks (block: ${line:-none})"
fails=$((16#${line:6:2}))
[ $fails -eq 0 ] || fail "$fails conformance check(s) failed (build/zx-next/screen.png)"
echo "ci_zx_next: clipboard conformance passed on the Next"

# Keys, as ZEsarUX's key events: 133 is Caps Shift, 138 Symbol Shift
# (its Ctrl key), 129 Enter, 140 Backspace, 142 Left; a letter is its
# ASCII code.
press()   { zrcp "send-keys-event $1 1" >/dev/null; }
release() { zrcp "send-keys-event $1 0" >/dev/null; }
tap()     { for k in "$@"; do press "$k"; done; sleep 0.15
            for k in "$@"; do release "$k"; done; sleep 0.15; }
tap 129                       # Enter: the message dialog
sleep 1
tap 97                        # a
tap 133 97                    # Caps Shift + a
tap 142                       # Left
tap 140                       # Backspace
tap 138 112                   # Symbol Shift + p: "
tap 133 138; tap 115          # EXTEND, s: Ctrl+S
tap 133 138; tap 49           # EXTEND, 1: F1
tap 133 138; tap 133 138; tap 102   # EXTEND twice, f: Alt+F
for _ in $(seq 20); do
    line=$(block)
    case $line in 525003*) break ;; esac
    sleep 0.5
done
DISPLAY=:$disp import -window root "$out/keys.png"
case $line in
    525003??00) echo "ci_zx_next: every key came back as promised" ;;
    525003*) fail "$((16#${line:8:2})) key(s) came back wrong (build/zx-next/keys.png)" ;;
    *) fail "the demo did not see all the keys (block: $line; build/zx-next/keys.png)" ;;
esac

zrcp exit-emulator >/dev/null 2>&1
echo "ci_zx_next: PASS"
