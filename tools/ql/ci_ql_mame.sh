#!/usr/bin/env bash
# SPDX-License-Identifier: LGPL-2.1-or-later
# The QL backend in MAME's QL: a second opinion on an accurate machine,
# beside ci_ql.sh's sQLux. Builds tests/ql_demo.c with C68 (xtc68) for
# flp1_, writes it to a QDOS DD floppy with qltools, boots MAME's ql with
# the original JS ROM and a Trump Card 256K (which reads the floppy), runs
# the demo, and checks from the QL's memory that
#   - the file, clipboard and clock checks of tests/conformance.c passed,
#   - ESC (after the dialog's ENTER) ends the program;
# then that the demo's file is on the floppy, byte for byte. Screenshots
# stay in build/ql-mame/.
#
#   tools/ql/ci_ql_mame.sh   (needs xtc68's qcc on PATH or under XTC68;
#                             MAME (MAME names it) with ql.zip and
#                             ql_trump256.zip in MAME_ROMS, default
#                             ~/.mame/roms; qltools on PATH or as QLTOOLS;
#                             Xvfb)
#
# MAME draws nothing into its snapshots with -video none, so it runs in a
# private Xvfb. Its Trump Card 768K never starts; the 256K one does.
# The emulators draw on this gate's own Xvfb: SDL prefers Wayland when the
# session has one, and then MAME opens on the desktop, unseen, and idles
# until the timeout (2026-12-22).
unset WAYLAND_DISPLAY
export SDL_VIDEODRIVER=x11

set -u
here=$(cd "$(dirname "$0")/../.." && pwd)
out=$here/build/ql-mame
mkdir -p "$out"
[ -n "${XTC68:-}" ] && PATH=$XTC68/bin:$PATH
MAME=${MAME:-$(command -v mame || true)}
QLTOOLS=${QLTOOLS:-$(command -v qltools || true)}
roms=${MAME_ROMS:-$HOME/.mame/roms}
command -v qcc >/dev/null 2>&1 || { echo "ci_ql_mame: no qcc (xtc68), skipped"; exit 0; }
[ -n "$MAME" ] && [ -x "$MAME" ] || { echo "ci_ql_mame: no MAME, skipped"; exit 0; }
[ -n "$QLTOOLS" ] && [ -x "$QLTOOLS" ] || { echo "ci_ql_mame: no qltools, skipped"; exit 0; }
command -v Xvfb >/dev/null 2>&1 || { echo "ci_ql_mame: no Xvfb, skipped"; exit 0; }
for z in ql ql_trump256; do
    [ -f "$roms/$z.zip" ] || [ -d "$roms/$z" ] || { echo "ci_ql_mame: no $z ROM set in $roms, skipped"; exit 0; }
done

# -- Build -----------------------------------------------------------------
( cd "$out" && qcc -O -DQL_DIR='"flp1_"' -I"$here/include" -I"$here/backends/textcell" \
    -I"$here/backends/zx" -I"$here/backends/ql" -I"$here/tests" -o qldemo \
    "$here"/src/endian.c "$here"/src/utf8.c "$here"/src/monobits.c \
    "$here"/backends/textcell/*.c "$here"/backends/ql/*.c \
    "$here"/tests/conformance.c "$here"/tests/ql_demo.c ) > "$out/build.log" 2>&1 \
    || { cat "$out/build.log"; echo "ci_ql_mame: FAIL: build"; exit 1; }
[ -s "$out/qldemo" ] || { cat "$out/build.log"; echo "ci_ql_mame: FAIL: build"; exit 1; }

# xtc68 ends the file with "XTcc" and the dataspace (a big-endian long);
# on a QDOS disk the dataspace lives in the directory entry instead.
trailer=$(tail -c 8 "$out/qldemo" | od -An -tx1 | tr -d ' \n')
[ "${trailer:0:8}" = "58546363" ] || { echo "ci_ql_mame: FAIL: qldemo has no XTcc trailer"; exit 1; }
data=$((16#${trailer:8:8}))
head -c -8 "$out/qldemo" > "$out/run_qldemo"
echo "ci_ql_mame: built qldemo, $(stat -c %s "$out/run_qldemo") bytes, dataspace $data"

# -- The floppy -------------------------------------------------------------
run=$out/run
rm -rf "$run"
mkdir -p "$run/ini" "$run/snap" "$run/cfg" "$run/nvram"
img=$run/flp.img
dd if=/dev/zero of="$img" bs=1024 count=720 status=none
cp "$out/run_qldemo" "$run/qldemo"
"$QLTOOLS" "$img" -fdd RPQL > /dev/null || { echo "ci_ql_mame: FAIL: qltools format"; exit 1; }
( cd "$run" && "$QLTOOLS" "$img" -W qldemo > /dev/null ) || { echo "ci_ql_mame: FAIL: qltools write"; exit 1; }
"$QLTOOLS" "$img" -x qldemo "$data" > /dev/null || { echo "ci_ql_mame: FAIL: qltools exec"; exit 1; }
rm -f "$run/qldemo"
printf 'skip_warnings 1\n' > "$run/ini/ui.ini"

# -- The run ----------------------------------------------------------------
# A plan keyed by emulated seconds: F1 (monitor) at the JS ROM's prompt,
# then EXEC_W the demo; then, once a second, look for the result block
# (its "RPQLDEMO" is written at run time) and follow its stage byte.
cat > "$run/gate.lua" <<'LUA'
local k = manager.machine.natkeyboard
-- The QL's CPU is the first device with a program space (an M68008).
local mem = nil
for _, dev in pairs(manager.machine.devices) do
  if not mem and dev.spaces and dev.spaces["program"] then mem = dev.spaces["program"] end
end
local function snap() manager.machine.video:snapshot() end
local sig = { 0x52, 0x50, 0x51, 0x4C, 0x44, 0x45, 0x4D, 0x4F }
local at, stage, next_look, step = nil, 0, 20, 0
local function find()
  for a = 0x28000, 0x7FFF0, 2 do
    if mem:read_u8(a) == sig[1] then
      local ok = true
      for j = 2, 8 do if mem:read_u8(a + j - 1) ~= sig[j] then ok = false; break end end
      if ok then return a end
    end
  end
  return nil
end
-- ESC pressed on the keyboard matrix itself: MAME's typing helper sends
-- character 27 as SHIFT+ESC, which QDOS reads as its (c) code.
local esc = nil
for _, port in pairs(manager.machine.ioport.ports) do
  for name, field in pairs(port.fields) do
    if name:sub(1, 3) == "ESC" then esc = field end   -- "ESC  @"
  end
end
local esc_up = nil
local function done(msg)
  print("RPQL " .. msg); io.stdout:flush(); manager.machine:exit()
end
emu.register_frame_done(function()
  local t = manager.machine.time.seconds
  if esc_up and t >= esc_up then esc:clear_value(); esc_up = nil end
  if step == 0 and t >= 9 then k:post_coded("{F1}"); step = 1 end
  if step == 1 and t >= 17 then k:post("exec_w flp1_qldemo\n"); step = 2 end
  -- After ESC, every frame: the stage byte says 4 only until QDOS takes
  -- the job's memory back.
  if step == 4 then
    local s = mem:read_u8(at + 8)
    if s == 4 then done("ended") return end
    if mem:read_u8(at) ~= sig[1] or mem:read_u8(at + 7) ~= sig[8] then done("ended (gone)") return end
  end
  if step < 2 or t < next_look then return end
  next_look = t + 1
  if t > 150 then done("timeout at stage " .. stage); return end
  if not at then
    at = find()
    if at then print(string.format("RPQL found at 0x%X", at)) end
    return
  end
  local s = mem:read_u8(at + 8)
  if s == 2 and step == 2 then
    snap()
    print("RPQL checked fails=" .. mem:read_u8(at + 9))
    k:post_coded("{ENTER}"); step = 3; next_look = t + 3
  elseif step == 3 then
    snap()
    if not esc then done("no ESC key in the QL's keyboard ports"); return end
    esc:set_value(1); esc_up = t + 0.3; step = 4
  end
  stage = s
end)
LUA

d=""
for n in $(seq 160 199); do
    [ -e /tmp/.X11-unix/X$n ] || [ -e /tmp/.X$n-lock ] || { d=:$n; break; }
done
[ -n "$d" ] || { echo "ci_ql_mame: FAIL: no free X display in :160-:199"; exit 1; }
Xvfb "$d" -screen 0 1024x768x24 -nolisten tcp > /dev/null 2>&1 &
xpid=$!
trap 'kill $xpid 2>/dev/null' EXIT
sleep 2
( cd "$run" && DISPLAY=$d timeout -k 10 400 "$MAME" ql -rompath "$roms" -exp trump256k \
    -flop1 "$img" -video soft -window -sound none -nothrottle -skip_gameinfo \
    -inipath "$run/ini" -cfg_directory "$run/cfg" -nvram_directory "$run/nvram" \
    -snapshot_directory "$run/snap" -seconds_to_run 200 -autoboot_script "$run/gate.lua" ) > "$out/run.log" 2>&1
rc=$?
/usr/bin/grep -a '^RPQL' "$out/run.log"
find "$run/snap" -name '*.png' -exec cp {} "$out/" \; 2>/dev/null
[ $rc -eq 0 ] || { tail -5 "$out/run.log"; echo "ci_ql_mame: FAIL: MAME stopped with $rc"; exit 1; }
/usr/bin/grep -a -q '^RPQL checked fails=0$' "$out/run.log" \
    || { echo "ci_ql_mame: FAIL: the checks did not all pass (screenshots in $out)"; exit 1; }
/usr/bin/grep -a -q '^RPQL ended' "$out/run.log" \
    || { echo "ci_ql_mame: FAIL: the demo did not end on ESC (screenshots in $out)"; exit 1; }

want=$(printf 'retroplat on QDOS\r\n' | od -An -tx1 | tr -d ' \n')
got=$("$QLTOOLS" "$img" -n rpdemo.txt 2>/dev/null | od -An -tx1 | tr -d ' \n')
[ "$got" = "$want" ] || { echo "ci_ql_mame: FAIL: rpdemo.txt is '$got', not '$want'"; exit 1; }
echo "ci_ql_mame: PASS"
