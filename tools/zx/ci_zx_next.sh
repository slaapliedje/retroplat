#!/usr/bin/env bash
# SPDX-License-Identifier: LGPL-2.1-or-later
# The Spectrum backend built for the Spectrum Next (RP_ZX_NEXT: the
# 80-column tilemap screen, saved screens in the Next's own memory), run
# under NextZXOS in ZEsarUX's Next. tests/zx_demo.c, built with ZX_FILES,
# goes onto a copy of the NextZXOS card ZEsarUX ships (tbblue.mmc) with an
# autoexec that starts it (tools/zx/mkautoexec.py); the gate then reads the
# demo's result block from memory over ZEsarUX's remote protocol:
#   - the file and clipboard conformance checks passed, files through
#     NextZXOS's esxDOS calls,
#   - NextZXOS gave an 8K page for saved screens, and a screen kept whole
#     and in part, painted over and put back, came back cell for cell,
#   - the keys it types (Caps Shift, Symbol Shift and EXTEND MODE
#     combinations, as in ci_zx.sh) all came back as tcell_zx.c promises,
# and, after ZEsarUX has stopped, that the file the demo wrote is on the
# card byte for byte. Screenshots are kept in build/zx-next/.
#
#   tools/zx/ci_zx_next.sh     ZESARUX=/path/to/zesarux if it is not on
#                              PATH; TBBLUE_MMC if ZEsarUX's tbblue.mmc is
#                              not beside it. Needs z88dk's zcc, python3,
#                              Xvfb, ImageMagick and mtools.
set -u
here=$(cd "$(dirname "$0")/../.." && pwd)
out=$here/build/zx-next
zesarux=${ZESARUX:-$(command -v zesarux 2>/dev/null)}
command -v zcc >/dev/null 2>&1 || { echo "ci_zx_next: no zcc, skipped"; exit 0; }
[ -n "$zesarux" ] && [ -x "$zesarux" ] || { echo "ci_zx_next: no ZEsarUX (set ZESARUX), skipped"; exit 0; }
mmc=${TBBLUE_MMC:-$(dirname "$zesarux")/tbblue.mmc}
[ -f "$mmc" ] || { echo "ci_zx_next: no NextZXOS card (set TBBLUE_MMC), skipped"; exit 0; }
for tool in Xvfb python3 mcopy mtype mren; do
    command -v $tool >/dev/null 2>&1 || { echo "ci_zx_next: no $tool, skipped"; exit 0; }
done
rm -rf "${out:?}"
mkdir -p "$out"
fail() { echo "ci_zx_next: FAIL: $*"; exit 1; }

( cd "$out" && zcc +zx -O3 --opt-code-size -vn -DRP_ZX_NEXT -DZX_FILES \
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
echo "ci_zx_next: built (RP_ZX_NEXT, ZX_FILES), result block at 0x$addr"

# The card: the first partition of tbblue.mmc, with the demo, an autoexec
# that runs it, NextZXOS's first-start autoexec out of the way, and the
# firmware's video timing chosen (8 would stop at its video test).
card=$out/card.mmc
cp "$mmc" "$card"
off=$(python3 -I -c 'import struct,sys; b=open(sys.argv[1],"rb").read(512); print(struct.unpack_from("<I",b,0x1C6)[0]*512)' "$card")
part="$card@@$off"
mmd -i "$part" ::/rp 2>/dev/null
mcopy -o -i "$part" "$out/nxdemo" ::/rp/nxdemo.bin || fail "copying the demo onto the card"
python3 -I "$here/tools/zx/mkautoexec.py" "$out/autoexec.bas" "c:/rp/nxdemo.bin" 24200 || fail "autoexec"
mren -i "$part" ::/nextzxos/autoexec.1st ::/nextzxos/autoexec.1of 2>/dev/null
mcopy -o -i "$part" "$out/autoexec.bas" ::/nextzxos/autoexec.bas || fail "copying the autoexec"
mtype -i "$part" ::/machines/next/config.ini | sed 's/^timing=8/timing=0/' > "$out/config.ini"
mcopy -o -i "$part" "$out/config.ini" ::/machines/next/config.ini || fail "config.ini"
mdel -i "$part" ::/RPDEMO.TXT 2>/dev/null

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
Xvfb :$disp -screen 0 1280x1024x24 >/dev/null 2>&1 &
xvfb_pid=$!
for _ in $(seq 50); do [ -e /tmp/.X11-unix/X$disp ] && break; sleep 0.1; done

( cd "$(dirname "$zesarux")" && exec env DISPLAY=:$disp "$zesarux" --noconfigfile \
    --nowelcomemessage --vo xwindows --zoom 1 --ao null --machine TBBlue \
    --enable-mmc --mmc-file "$card" --enable-divmmc-ports \
    --enable-remoteprotocol --remoteprotocol-port "$port" ) > "$out/zesarux.log" 2>&1 &
zpid=$!
zrcp() { timeout 30 python3 -I "$here/tools/zx/zrcp.py" "$port" "$@"; }
block() { zrcp "read-memory $((16#$addr)) 7" 2>/dev/null | head -1; }

stage=0; line=""
for _ in $(seq 90); do
    sleep 2
    kill -0 $zpid 2>/dev/null || fail "ZEsarUX stopped (build/zx-next/zesarux.log)"
    line=$(block)
    case $line in 5250*) stage=$((16#${line:4:2})); [ $stage -ge 2 ] && break ;; esac
done
DISPLAY=:$disp import -window root "$out/screen.png"
[ $stage -ge 2 ] || fail "the demo never finished its checks (block: ${line:-none}; build/zx-next/screen.png)"
fails=$((16#${line:6:2})); page=$((16#${line:10:2})); kwrong=$((16#${line:12:2}))
[ $fails -eq 0 ] || fail "$fails conformance check(s) failed (build/zx-next/screen.png)"
echo "ci_zx_next: file and clipboard conformance passed under NextZXOS"
[ $page -ne 0 ] || fail "NextZXOS gave no page for saved screens"
[ $kwrong -eq 0 ] || fail "$kwrong cell(s) of a saved screen came back wrong"
printf 'ci_zx_next: saved screens in page 0x%02X came back cell for cell\n' $page

# Keys, as ZEsarUX's key events: 133 is Caps Shift, 138 Symbol Shift
# (its Ctrl key), 129 Enter, 140 Backspace; a letter or digit is its ASCII
# code. Left is typed as the Spectrum types it, Caps Shift + 5: ZEsarUX
# sends its own Left key to the emulated joystick, which NextZXOS's
# joystick setting takes off the keyboard.
press()   { zrcp "send-keys-event $1 1" >/dev/null; }
release() { zrcp "send-keys-event $1 0" >/dev/null; }
tap()     { for k in "$@"; do press "$k"; done; sleep 0.3
            for k in "$@"; do release "$k"; done; sleep 0.3; }
tap 129                       # Enter: the message dialog
sleep 1
tap 97                        # a
tap 133 97                    # Caps Shift + a
tap 133 53                    # Caps Shift + 5: Left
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
    525003??00*) echo "ci_zx_next: every key came back as promised" ;;
    525003*) fail "$((16#${line:8:2})) key(s) came back wrong (build/zx-next/keys.png)" ;;
    *) fail "the demo did not see all the keys (block: $line; build/zx-next/keys.png)" ;;
esac

zrcp exit-emulator >/dev/null 2>&1
for _ in $(seq 20); do kill -0 $zpid 2>/dev/null || break; sleep 0.5; done
zpid=""
want=$(printf 'retroplat on esxDOS\r\n' | od -An -tx1 | tr -d ' \n')
got=$(mtype -i "$part" ::/RPDEMO.TXT 2>/dev/null | od -An -tx1 | tr -d ' \n')
[ "$got" = "$want" ] || fail "RPDEMO.TXT on the card is '${got:-missing}', not '$want'"
echo "ci_zx_next: the demo's file is on the card, byte for byte"
echo "ci_zx_next: PASS"
