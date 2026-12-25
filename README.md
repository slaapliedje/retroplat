# retroplat

The platform seam for vintage-targeting C programs, and one backend per
machine. Extracted from RetroWP, a portable word processor for vintage
machines, so that more than one
program can target an Atari ST, an Amiga, a Mac Classic, DOS or a ZX
Spectrum without writing the same backends again.

    include/platform.h   the seam: memory, file I/O, clipboard, timer, clock, font
                         metrics, text and rect drawing, images, windows,
                         dialogs, a byte transport, native<->UTF-8 conversion
    include/types.h      fixed-width types, status enum
    include/endian.h     explicit big-endian read/write helpers
    include/utf8.h       encode/decode, and which characters are two cells wide
    include/glyphrun.h   for a backend: text in a script its fonts lack (Greek)
    include/wideglyph.h  for a backend: the wide characters (Japanese) from a file
    src/                 the portable half: endian.c, utf8.c, fontpick.c, monobits.c,
                         polyfill.c (polygons by spans, wide lines as polygons),
                         glyphrun.c, script_glyphs.c and wideglyph.c (see "Scripts the
                         fonts lack")
    backends/host/       stub + POSIX, for building and testing off-target
    backends/atari/      GEM / VDI / TOS -- and, through gem4xe, the Atari
                         8-bit: the *_gem4xe.c files (see below)
    backends/amiga/      AmigaOS: graphics.library drawing, diskfont metrics,
                         serial and bsdsocket -- under any toolkit (see
                         "Toolkits" below)
    backends/reaction/   what a ReAction program adds to backends/amiga: the
                         dialogs, by requester.class and window.class (3.5+)
    backends/gadtools/   what a plain Intuition program adds to backends/amiga:
                         the dialogs, by EasyRequest and GadTools (2.04+)
    backends/mac/        Mac Classic Toolbox
    backends/dos/        DOS text mode (Open Watcom)
    backends/unix/       Unix (AMIX, Atari System V): files, the timer and the
                         transport for any program, and a terminal through
                         curses; a window program adds backends/x11 and motif
    backends/zx/         ZX Spectrum (48K, 128K, +2, +3): a 64-column text-cell
                         screen in its own 4x8 font, the keyboard, esxDOS
                         files (z88dk)
    backends/ql/         Sinclair QL (QDOS, Minerva): a 64-column text-cell
                         screen in MODE 8, the keyboard, QDOS files, SER1
                         and SER2 (C68, through xtc68)
    backends/textcell/   what DOS, Unix, the Spectrum and the QL share: the cell
                         metrics, the dialogs, and tcell.h, the text-cell
                         screen each gives
    backends/x11/        X11 through Xlib: drawing and core-font metrics,
                         X11R4's API (Atari System V, AMIX, any later X)
    backends/ft/         text and drawing into a plain buffer of 32-bit
                         pixels, FreeType and fontconfig, for any modern
                         toolkit
    backends/efl/        what a program on the Enlightenment libraries adds
                         to backends/ft: dialogs, a file selector, the
                         clipboard
    backends/motif/      what a Motif program adds to backends/x11: the
                         dialogs and the clipboard, Motif 1.1's API
    backends/qt/         Qt5 + QPainter (Linux, Windows, macOS)
    backends/win32/      Win32 GDI

About 22,000 lines. C89, big-endian-canonical on disk and wire, no dynamic
dependencies beyond an allocator wrapper the backend itself provides.

## Toolkits

A backend draws, measures and talks to the machine; the window, its menus
and often its dialogs belong to a toolkit, and where a machine has more
than one, which to use is the application's choice.

| Machine | Backend | Toolkit RetroWP uses | Others the backend would serve |
|---|---|---|---|
| Atari ST, TT, Falcon | `atari` | GEM (AES and VDI), dialogs in the backend | -- |
| Atari 8-bit | `atari` + `*_gem4xe.c` | gem4xe's GEM | -- |
| Amiga | `amiga` (+ `reaction` or `gadtools`) | three builds, chosen when RetroWP is built: **MUI** (3.8 and later), its dialogs in RetroWP's shell; **ReAction** (AmigaOS 3.5, 3.9, 3.1.4, 3.2), dialogs in `backends/reaction`; **Intuition and GadTools**, any Workbench from 2.04 with nothing added, dialogs in `backends/gadtools` | OS4's ReAction (PowerPC, its own compiler) |
| Mac Classic | `mac` | the Toolbox, dialogs in the backend | -- |
| DOS | `dos` + `textcell` | its own text screen, dialogs in `textcell` | -- |
| AMIX, Atari System V, terminal | `unix` + `textcell` | curses, dialogs in `textcell` | -- |
| ZX Spectrum | `zx` + `textcell` | its own text screen, dialogs in `textcell` (RetroWP itself does not fit) | -- |
| Sinclair QL | `ql` + `textcell` | its own text screen, dialogs in `textcell` | -- |
| AMIX, Atari System V, any X | `unix` + `x11` + `motif` | **Motif**, its 1.1 API: Atari System V's own 1.1; amigaux's 2.3.8 on AMIX (and on ASV through apkg); Open Motif 2.3.8 on Linux | `x11` alone under **Athena** (Xaw) or **Open Look** (OLIT), which AMIX 2.1 as Commodore shipped it has instead of Motif |
| Linux with the Enlightenment libraries | `unix` + `ft` + `efl` | **Elementary** (EFL 1.29) | `ft` alone under GTK, SDL or anything else that shows a bitmap |
| Linux, Windows, macOS | `qt`, `win32` | none: RetroWP has no shell for these (on Linux it runs as the EFL, Motif or terminal version) | Qt; Win32 GDI |

**The Amiga backend has no dialogs; a toolkit set adds them.** Pick the one
your program's window is made with, and link it beside `backends/amiga`:

- **`backends/reaction`**, for a program under ReAction (AmigaOS 3.5 and
  later): `plat_dialog_message` and `plat_dialog_choice` as requester.class
  requesters, `plat_dialog_form` as a window.class window of string and
  chooser gadgets. It opens the classes itself (`reaction_open`, in
  `reaction_internal.h`), each reached by its `*_GetClass()` because 3.2
  does not make every class's name public, and falls back to EasyRequest
  where requester.class is missing.
- **`backends/gadtools`**, for a program on plain Intuition, which runs on
  any Workbench from 2.04 with nothing installed: the questions as
  EasyRequests, `plat_dialog_form` as a GadTools window laid out in the
  screen's font (`gadtools_open`, in `gadtools_internal.h`). Escape in a
  text field cancels, by a string edit hook, as it does under ReAction.

Either blocks the application's window under each dialog (an empty
Intuition requester, and the busy pointer from Intuition V39), and takes
the window and the program's name from `reaction_set_window` or
`gadtools_set_window`. A MUI program gives its own (RetroWP's MUI build
does, in its shell). The rules all three keep: a requester's text is
shown as it is, never read as a format; and gadgets number 1, 2, ... from
the left with 0 for the rightmost, as EasyRequest does.
Nothing in `backends/amiga` needs a toolkit: drawing goes to the `RastPort`
the application hands it, whichever made the window. Likewise
`backends/x11` needs no Motif; `backends/motif` adds only the dialogs and
the clipboard, and no Athena or Open Look set is written yet.

## What belongs here, and what does not

The line is: **"how do I draw a rectangle on this machine" belongs here;
"what rectangles does my program want" does not.**

RetroWP's `platform/atari/app_shell.c` is 4,678 lines of word processor
and stayed behind, along with its action registry, keymap and help
viewer. This directory has no application in it at all, which is what
makes it shareable.

## Checking it

    make check          seam + host backend, native
    make check-atari    m68k-atari-mint-gcc
    make check-gem4xe   Calypsi cc65816 + gem4xe's kit (Atari 8-bit)
    make check-amiga    m68k-amigaos-gcc
    make check-reaction m68k-amigaos-gcc and the NDK 3.2 headers (ReAction dialogs)
    make check-gadtools m68k-amigaos-gcc (Intuition and GadTools dialogs)
    make check-mac      Retro68's m68k-apple-macos-gcc
    make check-dos      Open Watcom wcc
    make check-unix     this machine's cc and curses
    make check-zx       z88dk's zcc (ZX Spectrum)
    make check-ql       xtc68's qcc and C68's runtime (Sinclair QL)
    make check-x11      this machine's cc and Xlib
    make check-ft       this machine's cc, FreeType and fontconfig, and a run
    make check-efl      this machine's cc and EFL
    make check-motif    this machine's cc and Motif (with check-x11)
    make check-qt       Qt5 via pkg-config
    make check-iigs     ORCA/C via Golden Gate (portable half, so far)
    make check-all      every toolchain that is installed

There is nothing to link — a platform layer has no `main()`. The only
thing worth asserting standalone is that it **compiles against nothing
but its own headers**, which is precisely the property that makes it
shareable, and precisely the one a consuming application's build cannot
test: inside that build, the application's headers are already on the
include path.

This is not hypothetical. Four `metrics_*.c` files included RetroWP's
`docmodel.h` to read four text-style bits, invisibly, for as long as the
code existed. Those bits are now `PLAT_STYLE_*` in `platform.h`, next to
the `plat_font_open()` argument that consumes them, and `make check-all`
is what keeps the next one from lasting as long.

The style bits are bold, italic, underline, strikeout and outline.
`PLAT_STYLE_OUTLINE` (hollow letters) is the machine's own where it has one
(GEM's outlined effect, QuickDraw's outline); the Amiga and X11 backends draw
it themselves, the letters in the ink a pixel each way with the paper over the
middle, and measure it the same way. The text-cell backends ignore it.

An absent cross-toolchain skips rather than fails.

`backends/win32/` has no gate yet.

## The ZX Spectrum

`backends/zx/` is a text-cell backend, as DOS's is: a program written to
`backends/textcell/tcell.h` and `platform.h` runs on it unchanged. It is
built with z88dk (`zcc +zx`, its sccz80 compiler) and runs on a 48K, 128K,
+2 or +3, and on a Next in its Spectrum modes.

- **The screen** is 64 columns by 24 rows of 4x8 cells, drawn into the
  ULA's bitmap with the backend's own font (`font4x8.h`, generated by
  `tools/zx/font4x8.py`: ASCII, and code page 437's box lines, shades,
  blocks and arrows). A cell's colour is the PC's attribute, as on DOS. The
  Spectrum has one ink and one paper for each 8x8 square, which is two
  cells: the pair takes one cell's colours, and a cell whose colours are
  the other way round from the pair's is drawn inverted, so a highlight
  beside plain text still shows. Two different inks side by side cannot.
- **The keyboard** is read as a matrix, not through the ROM, so Symbol
  Shift with a letter is a character and not a BASIC keyword. The keys a
  PC has and the Spectrum does not:

  | Spectrum | gives |
  |---|---|
  | CAPS SHIFT + 5 6 7 8 | the arrows |
  | CAPS SHIFT + 0, + 9 | Backspace, Delete |
  | CAPS SHIFT + 3, + 4 | Page Up, Page Down |
  | CAPS SHIFT + 1, or BREAK | Esc |
  | CAPS SHIFT + 2 | Caps Lock |
  | SYMBOL SHIFT + Y, U, F, G, D, S, A, Q | `[`, `]`, `{`, `}`, `\`, a vertical bar, `~`, a backquote |
  | SYMBOL SHIFT + SPACE | Tab |
  | EXTEND MODE, then a letter | Ctrl + the letter |
  | EXTEND MODE, then 1-9, 0 | F1-F10 (with CAPS SHIFT: Shift + F) |
  | EXTEND MODE twice, then a letter or digit | Alt + it (the menus) |
  | EXTEND MODE twice, then ENTER | Alt alone |

- **Files** are esxDOS's (a DivMMC or DivIDE; the Next's NextZXOS answers
  the same calls). esxDOS 0.8 has no rename a program can count on, so
  `plat_file_rename` copies and deletes, after checking the new name is
  free. A path is esxDOS's own: `/DOCS/LETTER.TXT`, or relative to its
  current directory.
- **Memory** is z88dk's `malloc`; the program sets up the heap when it is
  linked. Set the stack yourself (`-pragma-define:REGISTER_SP=0xFF57`):
  z88dk otherwise keeps BASIC's, which the tape loader's CLEAR leaves just
  under the program, and the heap wraps round the top of memory onto the
  screen.
- **The clock** is the ROM's 50 Hz frame count.
- **The serial link** is one port, chosen when the program is linked,
  because z88dk gives both drivers the same names:
  `-DRP_ZX_SERIAL=1 ... -lrs232if1` for the Interface 1's RS-232 socket
  (300 to 19200 baud), `-DRP_ZX_SERIAL=2 ... -lrs232plus` for the
  128K/+2/+3's RS232/MIDI socket (300 to 9600). Without either, no port
  is listed and nothing opens. The endpoint is `serial:aux:<baud>`. Both
  are bit-banged with interrupts off, so a byte is caught only while the
  program waits for one: the far end **must** honour RTS/CTS. Writing
  times out if the far end never says it is ready, rather than hanging
  as the ROM's routine does. The Next's UART is still to come.

`make zx-ci` (`tools/zx/ci_zx.sh`) builds `tests/zx_demo.c` into a tape
and runs it in Fuse on a 48K, a 128K and a +3, under a private X display.
The demo runs `tests/conformance.c`'s clipboard checks and turns the
border green when they pass, red when one fails. The gate then types
keys whose results the demo knows, and the border turns cyan when every
one came back as this table promises, magenta when one did not.

**The Spectrum Next.** A program built for the plain Spectrum (`zcc +zx`)
runs on the Next as it is. Built with `-DRP_ZX_NEXT` as well, the screen
is the Next's tilemap in its text mode instead: 80 columns by 24 rows,
each cell with its own ink and paper from the PC's sixteen and eight,
the glyphs this backend's own 4x8 font doubled across to 8x8. The ULA's
output is turned off and its 16K bank holds the tilemap and glyphs; the
CPU runs at 28 MHz while the screen is open, and both are put back on
close. The Next's registers are reached through its ports (0x243B and
0x253B), so the build is still `+zx`: z88dk's own `+zxn` start-up resets
the machine under ZEsarUX before `main`. Files, keys and the clock are
the Spectrum's; files go through NextZXOS's esxDOS calls. The characters
are read back from the tilemap rather than kept twice. Saved screens
(`tcell_keep`, 3,840 bytes for a whole one) go in an 8K page of the
Next's own RAM that NextZXOS hands out (`IDE_BANK`), mapped in at
0x2000 only while they are copied; without NextZXOS, or with no page to
spare, they come from the heap as on any Spectrum.

**The Next's UART and Wi-Fi** are `-DRP_ZX_SERIAL=3` and need no library: the
Next's own UART, with a receive buffer the hardware fills, so bytes
arrive whether or not the program is waiting and the far end needs no
handshake. 1200 to 115200 baud; the prescaler is worked out from the
clock NextReg 0x11 names. It drives the ESP's UART, the one on the Wi-Fi
header, which is also the one the MiSTer's Next core wires to the
MiSTer's own serial line. On a real Next that UART reaches the Wi-Fi
module, so the same build also opens `tcp:host:port`: it speaks the
ESP8266's AT commands at 115200 (`AT+CIPSTART`, `AT+CIPSEND` and its `>`,
the module's `+IPD,n:`), with what arrives during a send kept in a
512-byte ring until it is read. The module must already be on a network
-- NextZXOS's own Wi-Fi set-up keeps the network and its password -- so
retroplat never sees either. `make check-zx-esp` (in `check-all`)
compiles the transport on the host against a pretend ESP8266
(`tests/zx_esp_host.c`): the dialogue, an echo, data in the middle of a
send, a refused connection, no module, the far end closing. It has not
met a real ESP8266. `tests/zx_serial.c` built with it has passed on
the MiSTer's Next core against `tools/zx/serial_peer_tty.py` on that
line: all 256 byte values each way at 9600, 115200, 57600, 38400 and
19200. To repeat it, put the binary on the core's card with
`tools/zx/mkautoexec.py`'s `nextzxos/autoexec.bas`, start the peer on the
MiSTer's `/dev/ttyS1`, and load the core. There is no emulator gate:
ZEsarUX connects its Next's UART to a host device only from its menu.

`make zx-next-ci` (`tools/zx/ci_zx_next.sh`) runs the demo built with
`RP_ZX_NEXT` and `ZX_FILES` under NextZXOS in ZEsarUX's Next
(`--machine TBBlue`), from a copy of the NextZXOS card ZEsarUX ships
(`tbblue.mmc`, or `TBBLUE_MMC`) with an autoexec that starts it
(`tools/zx/mkautoexec.py`) and the firmware's video timing chosen. It
reads from memory that the file and clipboard checks passed, that
NextZXOS gave a page for saved screens and a screen kept and put back
came back cell for cell, and that every key came back; then that the
demo's file is on the card. Left is sent as Caps Shift + 5, since
ZEsarUX gives its own Left key to the emulated joystick.

`make zx-serial-ci` (`tools/zx/ci_zx_serial.sh`) runs `tests/zx_serial.c`
in Fuse on a 48K with an Interface 1 whose RS-232 lines are two FIFOs,
with `tools/zx/serial_peer.py` at the far end. At 9600 and then 19200
baud the Spectrum sends a hello, takes all 256 byte values, and sends them
back; both ends check every byte. Fuse moves bytes, not timed bits, so the
rates themselves want a real cable to prove. Its FIFOs are not the bare
line, either: a 0 byte travels as 0 `*`, and 0 before anything else is
Fuse's own signalling, which the peer decodes. The 128's socket is
compiled by `make check-zx` but not run, as no emulator here gives it a
far end.

`make zx-esxdos-ci` (`tools/zx/ci_zx_esxdos.sh`) runs the file checks
under the real esxDOS: the demo built with `ZX_FILES`, in ZEsarUX, on a
48K whose DivMMC boots esxDOS 0.8.9 from an SD card image the script
makes (a FAT16 partition holding esxDOS's `SYS`, `BIN` and `TMP`). It reads
the demo's results from its memory through ZEsarUX's remote protocol
(`tools/zx/zrcp.py`), and the file the demo leaves from the card with
mtools. Point `ESXDOS_KIT` at the unpacked release from esxdos.org, and
`ZESARUX` at the emulator if it is not on the path. Not ZEsarUX's own
esxDOS handler, which serves a host folder but is not esxDOS: it empties
a file opened for writing in any mode, and has no `F_FGETPOS`, so three of
the checks fail under it that pass under esxDOS.

The demo is about 39 KB, most of it the text-cell dialogs, the
conformance checks and the screen code; z88dk's sccz80 makes large code
from 32-bit arithmetic, so a program that is short of room on a 48K
should keep `u32` out of its inner loops.

## The Sinclair QL

`backends/ql` is a QL backend for QDOS (and Minerva, which sQLux runs),
built with **C68** through [xtc68](https://codeberg.org/stronnag/xtc68),
its cross-compiler for POSIX hosts. xtc68 builds with meson; C68's headers
and libraries are a separate download, its "runtime disk 1"
(`424frun1.zip`, from the C68 page of the sinclairql.net archive), which
xtc68's `sdk-install.sh` installs beside it. Two things to know:

- C68's headers include `SYS/types.h` in capitals and the installer writes
  `sys/`: on a case-sensitive file system, link `SYS` to `sys` in the
  install's `include/`.
- `qcc` finds its passes (`qcpp`, `c68`, `as68`, `qld`) on `PATH`. Put
  xtc68's `bin/` there, or give the Makefile `XTC68=` (the install's
  prefix).

**The screen** is the QL's own, drawn straight into its memory in the
8-colour mode (MODE 8, 256 x 256): 64 columns of 4-pixel cells in 25 rows
of 10 lines, with the Spectrum backend's font, which has the box-drawing
characters the QL's ROM font lacks. A 4-pixel cell is exactly one word of
MODE 8's screen, and the QL's eight colours are the PC's eight base
colours, so the seam's colours map one for one (a PC colour and its bright
half are one colour here; text that would vanish is drawn black or white).
`tcell_ql_open` switches the mode and `tcell_ql_close` puts the old one
back.

**Keys** come from a console channel whose cursor is turned on once, which
gives it the keyboard, and then off, so QDOS never draws over a cell. The
QL keyboard has no Home, End, Page Up or Down, Backspace or Delete, and its
software uses the arrows instead: ALT+left and right are Home and End,
SHIFT+up and down Page Up and Down, CTRL+left Backspace, CTRL+right
Delete; SHIFT+F1-F5 are F6-F10, ALT with a key is Alt. The QL's own
characters (the pound sign, accented letters, Greek letters, arrows) come
through as Unicode. `tcell_ql.c`'s comment has the whole table. sQLux
sends a PC's keys in the same way.

**Files** are C68's stdio, which makes QDOS's calls: a name is QDOS's
(`win1_letters_draft_txt`), and a name with no device is in the
program's data directory.

**The clock.** C68's `clock()` does not move while a job sleeps, and the
QL's own clock counts whole seconds, so `system_ql.c` links a routine of
four 68000 words onto QDOS's poll list, which counts frames (50 a second).
It lives in the common heap, owned by job 0, so a program killed before
it unlinks it leaves QDOS calling memory that is still there.

**Serial.** `serial:ser1:9600` or `serial:ser2:...` (`aux` is SER1), with
`:hard` for the port's handshake lines. QDOS sets one rate for both ports.
The rates listed are 9600 down to 1200, which a stock QL receives
reliably: its serial input goes through the keyboard processor (the
8049), which loses bytes above 9600. A QL with the Hermes replacement
does 19200; that is not detected. There is no TCP.

**The gates.** `make ql-ci` (`tools/ql/ci_ql.sh`) builds `tests/ql_demo.c`
and runs it in [sQLux](https://github.com/SinclairQL/sQLux) with no
window, a host folder as `WIN1`. `tools/ql/qlctl.py` drives sQLux through
its control channel (the one sQLux's own MCP tool uses: keys, memory and
the screen), and the gate reads the demo's result from the QL's memory,
found by an eight-byte signature the demo writes at run time. It checks:

- the file, clipboard and clock checks;
- that eleven keys come back as promised, including Backspace, Home,
  Page Down and the pound sign;
- that ESC ends the program;
- that the file the demo wrote is on the host.

`make ql-serial-ci` (`tools/ql/ci_ql_serial.sh`) runs `tests/ql_serial.c`
with SER1 on one end of a pseudo-terminal pair (socat) and
`tools/zx/serial_peer_tty.py` on the other. All 256 byte values go each
way at 9600, 4800, 2400 and 1200, checked at both ends. A pty passes bytes
at once, so this proves the data path, the rate changes and the raw
channel, not the line's timing; that needs a QL and a cable. Set `SQLUX`
to sQLux's binary if it is not on the path, with its `roms/` beside its
`build/` (or `SQLUX_ROMS`).

`make ql-mame-ci` (`tools/ql/ci_ql_mame.sh`) is a second opinion on a
more exact machine: MAME's `ql` with the original JS ROM and a Trump
Card 256K. It builds the demo for `flp1_`, writes it to a QDOS floppy
image with [qltools](https://codeberg.org/stronnag/qltools), and a Lua
script types `EXEC_W`, reads the same result block, presses ENTER for
the dialog and ESC on the keyboard matrix (MAME's typing helper sends
character 27 as SHIFT+ESC). It checks the file, clipboard and clock
checks, that ESC ends the program, and that the demo's file is on the
floppy. It runs in a private Xvfb, since MAME's snapshots are black with
`-video none`, and takes about ten seconds. `MAME`, `QLTOOLS` and
`MAME_ROMS` (default `~/.mame/roms`, needing `ql` and `ql_trump256`) name
the tools. MAME's Trump Card 768K never starts.

The demo is about 37 KB.

## The byte transport and TCP

`plat_transport_open` takes an endpoint by prefix. `serial:` works on the
ST, the Amiga, the Mac and DOS. `tcp:<host>:<port>` is a TCP client:

- **host**: POSIX sockets, always.
- **Amiga**: `bsdsocket.library` (AmiTCP, Miami, Roadshow, an emulator's
  bsdsocket emulation), always compiled in -- the calls go through the
  library, so it costs about 2 KB. The library is opened with the
  connection; without a TCP stack, the open answers `WP_UNSUPPORTED`.
- **Atari**: MiNTnet, and **opt-in: build with `-DRP_ATARI_TCP`**.
  mintlib's resolver, socket and select code costs a GEM program about
  68 KB even if it never connects, which a 1 MB plain-TOS machine cannot
  spare. With the define, the MiNT cookie gates the socket calls at run
  time. **STinG** (plain TOS or EmuTOS) is always compiled in, since it
  costs about 1 KB and nothing from mintlib (`-DRP_ATARI_NO_STING` drops
  it). `tcp:` tries MiNTnet first and STinG second, each gated on its
  cookie; with neither, it answers `WP_UNSUPPORTED`. A STinG port has to be
  switched on already (STNGPORT.CPX or STING.INF); the backend does not
  choose one. As with MiNTnet, a dotted address skips the resolver, and a
  name goes to STinG's resolve(), which has no timeout of its own.

A dotted address skips the resolver; a real name is looked up with
`gethostbyname`, which has no timeout and can block when the DNS server is
unreachable. Everything else waits at most the caller's timeout.

## The Atari 8-bit, through gem4xe

[gem4xe](https://github.com/slaapliedje/gem4xe) is GEM for a 65816-accelerated
Atari XL/XE. The ST backend's VDI-facing files -- `dialog_atari.c`,
`draw_atari.c`, `metrics_atari.c` -- compile **unchanged** against its GEM.
The rest of the ST backend talks GEMDOS/BIOS/XBIOS directly, so those five
pieces have siblings: `file_`, `mem_`, `clipboard_`, `transport_` and
`timer_gem4xe.c`. A consumer building for the 8-bit compiles the three shared
files plus those five; one building for the ST leaves the five out.

Each `*_gem4xe.c` is wrapped in `#ifdef GEM4XE_APP_GEM_H`, which only gem4xe's
`gem.h` defines. That is what lets `check-atari` take `backends/atari/*.c`
whole -- and it is also why `check-atari` passing **says nothing** about the
gem4xe files: under m68k gcc each one compiles to an empty object.
`check-gem4xe` is their gate. It compiles the 8-bit set with Calypsi against
gem4xe's kit, then requires every `*_gem4xe` object to define a function, so a
kit that stopped defining the guard macro cannot empty them silently.

Point it elsewhere with `CALYPSI=` (the toolchain root) and `GEM4XE_SDK=` (an
unpacked `gem4xe-sdk`, or `build/gem4xe-sdk` in a gem4xe tree after
`make sdk`).

## Consuming it

Point the application's build at `include/` and one `backends/<target>/`,
and compile the backend's `.c` files alongside your own. RetroWP does it
with a `RETROPLAT ?= ../retroplat` knob:

    make RETROPLAT=/path/to/retroplat

Header *filenames* are the same ones RetroWP used before the move
(`types.h`, not `retroplat_types.h`), so an existing consumer's
`#include "types.h"` keeps resolving — to this copy, once the old file is
gone and this directory is on the path.

Two things a consumer should know:

- **`plat_gc` is opaque, and a windowed application needs more.** Each
  backend ships a `metrics_<target>_internal.h` exposing its own graphics
  context (on Atari, `atari_gc { VdiHdl vdi; short window_handle; }`)
  because the application owns its window. That is a documented
  per-backend escape hatch, not a leak.
- **`types.h` may collide.** If your project already defines its own
  `u8`/`u16`/`u32`, a strict C89 compiler is entitled to reject the
  duplicate typedefs when one file includes both. Have yours include this
  one rather than restate it.

## Scripts the fonts lack

Greek was the first script the machines' own fonts cannot show, Cyrillic the
second, and each is shown two ways, the machine's own:

- **Bitmap screens (ST, Amiga, Mac)** draw it through `glyphrun.h`. A letter
  the shape of a Latin one (Greek A, B, E ... omicron; Cyrillic А, В, Е ... а,
  е, о) is that letter in the face in use; the rest are drawings of retroplat's
  own (`tools/greek_glyphs.txt`, `tools/cyrillic_glyphs.txt`, in the style of
  the ST's 8x16 and 8x8 system fonts, turned into `src/script_glyphs.c` by
  `tools/make_script_glyphs.py`), scaled by whole pixels
  to the face and drawn with `plat_draw_mono`. A backend says how big the face's
  capitals are, where its baseline sits, and whether its strokes are hairlines
  (the Mac's and an Amiga disk font's are; the glyphs are then thinned to match).
  The ST keeps its own run walker, for its printers, but draws from the same
  tables.
- **DOS text mode** loads the DOS code page made for the script into the VGA or
  EGA font (737 for Greek, 866 for Cyrillic), as a Greek or Russian DOS machine
  did, when the screen has that script on it, and 437 again when it does not
  (`backends/dos/draw_dos.c`). The font is built from the ROM's own 437 font
  plus `tools/dos_greek_glyphs.txt`'s and `tools/dos_cyrillic_glyphs.txt`'s
  drawings, by recipes `tools/make_dos_codepages.py` writes. CGA, MDA and
  Hercules have the font in ROM and show only what 437 has.

**Japanese** (and any script of thousands of characters) is too big for the
tables: its drawings are a file, `WPCJK.FNT`, which `tools/make_wide_font.py`
makes from the public-domain Shinonome 16 in `tools/fonts/` (JIS X 0208,
16x16; `tools/fonts/SHINONOME.txt` has its licence and source). `wideglyph.h`
reads a glyph when it is drawn and keeps it in a cache allocated on first
use; the application says where the file is (`rp_wide_set_file`).
`utf8_east_asian_wide` (utf8.h) says which characters are two cells wide,
for an application's layout and the backends alike, so text measures the
same whether the file is there or not -- without it, an empty box. The
format is in `make_wide_font.py`'s header.

Another script is another drawing file and map in `make_script_glyphs.py` for
the bitmap screens, and another entry in `make_dos_codepages.py`'s `PAGES`
(866 for Cyrillic, 862 for Hebrew) for DOS. An Amiga disk face is sized by
its own 'H' (draw_amiga.c), since guessing its capitals from its ascent drew
the glyphs a size too small beside it.

## Not here yet

**Apple IIGS** (65816 / GS/OS System 6.x). No backend is written, but the
toolchain is chosen and gated:

- **ORCA/C 2.2** through Golden Gate's `iix`. ORCA/C ships the GS/OS toolbox
  headers and writes OMF, the format GS/OS loads. `int` is 16 bits and pointers
  are 32, as on DOS. `make check-iigs` compiles the portable half under ORCA's
  full lint today, and picks up `backends/iigs/*.c` from the first file. Set
  `IIX=` to your `iix`.
- ORCA/C takes no `-I`, and a quoted `#include` searches the **current
  directory**, then ORCA's own `Libraries:ORCACDefs:`, which has its own
  `types.h`, `memory.h`, `font.h`, `event.h` and `window.h`. Run from anywhere
  else, `types.h` here is not the one found. `tools/iigs/orca_check.sh` stages
  flat and compiles from inside the stage for that reason; a consumer's build
  will need the same care.
- The 65816 is the first **little-endian** target since DOS, so file and wire
  I/O need `backends/dos/`'s byte-swap treatment.
- The Calypsi route (`tools/raw2omf.py`) is kept but was not chosen: Calypsi
  has no IIGS runtime or toolbox headers, and needs that converter for OMF.

**Commodore 900** (Zilog Z8001 / Coherent). Planned, with no toolchain
confirmed. There is no Z8000 cross-compiler in maintained form; the route is
Coherent's own `cc`, inside Michal Pleban's headless
[commodore-900-emulator](https://github.com/MichalPleban/commodore-900-emulator),
whose bundled Coherent disk carries Mark Williams' tools. Whether that `cc`
accepts C89 -- prototypes, `const` -- or only K&R C is the open question,
and the first thing to answer. Its backend would be this library's first
terminal (tty) backend rather than a GUI one. The CPU is big-endian.

## Naming

The symbols still read `wp_status` / `WP_OK`, from RetroWP. Renaming them
to `plat_`/`PLAT_` is mechanical and touches every file in every
consumer, so it is deliberately deferred rather than mixed into the move
— new additions to the seam use `PLAT_` from the start, as
`PLAT_STYLE_*` already does.

## Licence

**LGPL-2.1-or-later.** `COPYING.LIB` carries the text, and every source file
carries `SPDX-License-Identifier: LGPL-2.1-or-later`.

The library half of the choice is the point: link retroplat from anything you
like, including a program under terms of your own — what the licence asks is
that changes **to retroplat itself** stay available, and that a program you hand
someone leaves them able to relink it against a modified copy (section 6).

It is the same licence gem4xe's application kit and cflib use, so a program built
from all three — as the Atari 8-bit build of GACS is — answers to one set of
library terms rather than three.
