#!/usr/bin/env bash
# SPDX-License-Identifier: LGPL-2.1-or-later
# The Spectrum backend's files under esxDOS: tests/zx_demo.c built with
# ZX_FILES, run in ZEsarUX on a 48K with a DivMMC running the real esxDOS
# firmware from an SD card image made here (a FAT16 partition holding
# esxDOS's SYS, BIN and TMP). It checks, through ZEsarUX's remote
# protocol rather than the screen:
#   - the demo ran tests/conformance.c's file and clipboard checks and none
#     failed (its result block, _zx_demo_result in the link map),
#   - the file it leaves behind is on the card, with the right bytes, and
#     the checks left nothing else.
#
# Not ZEsarUX's own esxDOS handler (--enable-esxdos-handler), which serves
# a host folder but is not esxDOS: it opens every write mode by emptying
# the file, and has no F_FGETPOS.
#
#   ESXDOS_KIT=/path/to/esxdos089 tools/zx/ci_zx_esxdos.sh
#       the esxDOS 0.8.9 release unpacked (ESXMMC.BIN, SYS/, BIN/, TMP/),
#       from esxdos.org; ZESARUX=/path/to/zesarux if it is not on PATH.
#       Needs z88dk's zcc, python3, sfdisk, mkfs.fat and mtools.
set -u
here=$(cd "$(dirname "$0")/../.." && pwd)
out=$here/build/zx-esxdos
zesarux=${ZESARUX:-$(command -v zesarux 2>/dev/null)}
command -v zcc >/dev/null 2>&1 || { echo "ci_zx_esxdos: no zcc, skipped"; exit 0; }
[ -n "$zesarux" ] && [ -x "$zesarux" ] || { echo "ci_zx_esxdos: no ZEsarUX (set ZESARUX), skipped"; exit 0; }
kit=${ESXDOS_KIT:-}
[ -n "$kit" ] && [ -f "$kit/ESXMMC.BIN" ] && [ -d "$kit/SYS" ] \
    || { echo "ci_zx_esxdos: no esxDOS kit (set ESXDOS_KIT), skipped"; exit 0; }
for tool in sfdisk mkfs.fat mcopy mtype mdir; do
    command -v $tool >/dev/null 2>&1 || { echo "ci_zx_esxdos: no $tool, skipped"; exit 0; }
done
rm -rf "${out:?}"
mkdir -p "$out"
fail() { echo "ci_zx_esxdos: FAIL: $*"; exit 1; }

# The card: 32 MB, an MBR with one FAT16 partition from 1 MB.
card=$out/sd.img
part="$card@@1M"
dd if=/dev/zero of="$card" bs=1M count=32 status=none
echo 'start=2048, type=6' | sfdisk -q "$card" >/dev/null 2>&1 || fail "sfdisk"
mkfs.fat -F 16 -n RETROPLAT --offset 2048 "$card" $(( (32 * 1024 - 1024) )) >/dev/null 2>&1 || fail "mkfs.fat"
mcopy -s -i "$part" "$kit/SYS" "$kit/BIN" "$kit/TMP" ::/ || fail "copying esxDOS onto the card"

( cd "$out" && zcc +zx -O3 --opt-code-size -vn -DZX_FILES \
    -pragma-define:REGISTER_SP=0xFF57 -pragma-define:CRT_STACK_SIZE=512 \
    -pragma-define:CRT_ORG_CODE=24200 \
    -I"$here/include" -I"$here/backends/textcell" -I"$here/backends/zx" -I"$here/tests" \
    "$here"/src/endian.c "$here"/src/utf8.c "$here"/src/monobits.c \
    "$here"/backends/textcell/*.c "$here"/backends/zx/*.c \
    "$here"/tests/conformance.c "$here"/tests/zx_demo.c \
    -o zxdemo -create-app -lesxdos -m ) > "$out/build.log" 2>&1 \
    || { cat "$out/build.log"; fail "build"; }
addr=$(sed -n 's/^_zx_demo_result *= \$\([0-9A-F]*\).*/\1/p' "$out/zxdemo.map")
[ -n "$addr" ] || fail "no _zx_demo_result in the map"
echo "ci_zx_esxdos: built (ZX_FILES), result block at 0x$addr"

# A port of our own for the remote protocol.
port=""
for p in $(seq 10070 10099); do
    (exec 3<>/dev/tcp/127.0.0.1/$p) 2>/dev/null || { port=$p; break; }
done
[ -n "$port" ] || fail "no free port for ZEsarUX's remote protocol"

# Run from ZEsarUX's own directory, where its ROMs (esxmmc085.rom) are.
( cd "$(dirname "$zesarux")" && exec "$zesarux" --noconfigfile --nowelcomemessage \
    --vo null --ao null --machine 48k \
    --enable-mmc --mmc-file "$card" --enable-divmmc --divmmc-rom "$kit/ESXMMC.BIN" \
    --enable-remoteprotocol --remoteprotocol-port "$port" \
    --fastautoload --tape "$out/zxdemo.tap" ) > "$out/zesarux.log" 2>&1 &
zpid=$!
trap 'kill $zpid 2>/dev/null' EXIT
zrcp() { python3 -I "$here/tools/zx/zrcp.py" "$port" "$@"; }

# Poll the result block until the checks are done.
stage=0
for _ in $(seq 120); do
    sleep 1
    kill -0 $zpid 2>/dev/null || fail "ZEsarUX stopped (build/zx-esxdos/zesarux.log)"
    line=$(zrcp "read-memory $((16#$addr)) 5" 2>/dev/null | head -1)
    case $line in 5250*) stage=$((16#${line:4:2})); [ $stage -ge 2 ] && break ;; esac
done
zrcp "save-screen $out/screen.scr" >/dev/null 2>&1
python3 -I "$here/tools/zx/scr2png.py" "$out/screen.scr" "$out/screen.png" 2>/dev/null
[ $stage -ge 2 ] || fail "the demo never finished its checks (block: ${line:-none})"
fails=$((16#${line:6:2}))
[ $fails -eq 0 ] || fail "$fails conformance check(s) failed (build/zx-esxdos/screen.png)"
echo "ci_zx_esxdos: file and clipboard conformance passed under esxDOS"

# ZEsarUX writes the card back when it exits.
zrcp exit-emulator >/dev/null 2>&1
for _ in $(seq 20); do kill -0 $zpid 2>/dev/null || break; sleep 0.5; done
kill $zpid 2>/dev/null
trap - EXIT

want=$(printf 'retroplat on esxDOS\r\n' | od -An -tx1 | tr -d ' \n')
got=$(mtype -i "$part" ::/RPDEMO.TXT 2>/dev/null | od -An -tx1 | tr -d ' \n')
[ "$got" = "$want" ] || fail "RPDEMO.TXT on the card is '${got:-missing}', not '$want'"
echo "ci_zx_esxdos: the demo's file is on the card, byte for byte"
leftover=$(mdir -b -i "$part" ::/ 2>/dev/null | grep -v -E '^::/((SYS|BIN|TMP)/?|RPDEMO\.TXT)$')
[ -z "$leftover" ] || fail "the checks left files behind: $leftover"
echo "ci_zx_esxdos: PASS"
