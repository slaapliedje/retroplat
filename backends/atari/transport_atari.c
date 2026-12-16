/* SPDX-License-Identifier: LGPL-2.1-or-later */
#include <stddef.h>
#include <string.h>
#include <mint/osbind.h>
#include <mint/ostruct.h>
#include <mint/mintbind.h>
#include <mint/dcntl.h>
#include <mint/cookie.h>   /* the RSVF cookie, for the faster SCC rates */
#ifdef RP_ATARI_TCP
#include <mint/cookie.h>
#include <sys/types.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <netinet/in.h>
#include <arpa/inet.h>
#include <netdb.h>
#include <fcntl.h>
#include <unistd.h>
#include <errno.h>
#include <signal.h>
#endif
#include "platform.h"

/* Real RS-232 transport (T6.3) over the ST's AUX BIOS device (DEV_AUX=1,
   the classic Bconin/Bconout/Bconstat/Bcostat convention -- verified
   against mint/ostruct.h, not guessed).

   "tcp:<host>:<port>" is a TCP client over MiNTnet, further down this
   file, and it is OPT-IN AT COMPILE TIME: build with -DRP_ATARI_TCP to
   get it. mintlib's resolver, socket and select code costs a GEM program
   about 68 KB whether or not it ever opens a connection, which is RAM a
   1 MB plain-TOS machine cannot spare for code it cannot run; a program
   that wants the network says so. Without the define, "tcp:" answers
   WP_UNSUPPORTED exactly as it always has. With it, FreeMiNT's socket
   calls (Fsocket et al, GEMDOS 0x160+), which do not exist under plain
   TOS/EmuTOS, are gated at run time on the MiNT cookie: no cookie (or
   MiNT with no network stack loaded) is WP_UNSUPPORTED -- never a crash
   or a hang on a plain machine. Other prefixes are WP_UNSUPPORTED too,
   honestly, not silently accepted.

   Plain TOS reaches the network through STinG instead, and "tcp:" falls
   to it when MiNTnet is not there (or not compiled in). STinG is a few
   hundred bytes of code and needs nothing from mintlib, so it is ON in
   every build; -DRP_ATARI_NO_STING leaves it out. It is gated on STinG's
   own cookie in the same way. */

/* endpoint format: "serial:<device>:<baud>[:<flow>]" (platform.h's own
   doc comment already establishes the first three fields). <device> is
   "aux" (whatever AUX is mapped to), a port's name (MODEM1, MODEM2,
   SERIAL1, SERIAL2, LAN -- see "Choosing a port" below), or a MiNT
   device path; any other word is taken as "aux", as it always was.

   BAUD CEILING. 19200 is not a limit this file invented: it is the top
   of Rsconf()'s speed table (BAUD_19200 == 0 in mint/ostruct.h, and the
   XBIOS #15 documentation lists exactly 0=19200 .. 15=50). On the ST
   that ceiling is the MFP 68901's timer-D baud generator. Machines with
   an SCC (Z85C30 -- Mega STE, TT, Falcon) can drive the line far faster,
   but not through this BIOS entry point: reaching those rates needs
   either HSMODEM (which extends the BIOS with additional speed indices)
   or direct SCC register programming (WR12/WR13 time constants), both of
   which are machine-specific and outside the plain-TOS baseline this
   backend targets. So the table below is complete and correct for the
   interface actually being used; a faster link is a separate piece of
   work, not a missing case here. */
static wp_bool parse_baud(const char *s, const char *end, short *out_idx)
{
    long value = 0;
    wp_bool any_digit = WP_FALSE;

    while (s < end && *s >= '0' && *s <= '9') {
        value = value * 10 + (long)(*s - '0');
        /* Bail the moment we exceed the fastest supported rate. Besides
           rejecting junk early, this bounds `value` so a long digit run
           cannot overflow a 32-bit long (signed overflow is undefined,
           and the previous unbounded loop could reach it). */
        if (value > 19200L) return WP_FALSE;
        s++;
        any_digit = WP_TRUE;
    }
    if (!any_digit || s != end) return WP_FALSE;

    switch (value) {
    case 19200: *out_idx = BAUD_19200; return WP_TRUE;
    case 9600:  *out_idx = BAUD_9600;  return WP_TRUE;
    case 4800:  *out_idx = BAUD_4800;  return WP_TRUE;
    case 3600:  *out_idx = BAUD_3600;  return WP_TRUE;
    case 2400:  *out_idx = BAUD_2400;  return WP_TRUE;
    case 2000:  *out_idx = BAUD_2000;  return WP_TRUE;
    case 1800:  *out_idx = BAUD_1800;  return WP_TRUE;
    case 1200:  *out_idx = BAUD_1200;  return WP_TRUE;
    case 600:   *out_idx = BAUD_600;   return WP_TRUE;
    case 300:   *out_idx = BAUD_300;   return WP_TRUE;
    case 200:   *out_idx = BAUD_200;   return WP_TRUE;
    case 150:   *out_idx = BAUD_150;   return WP_TRUE;
    case 134:   *out_idx = BAUD_134;   return WP_TRUE;
    case 110:   *out_idx = BAUD_110;   return WP_TRUE;
    case 75:    *out_idx = BAUD_75;    return WP_TRUE;
    case 50:    *out_idx = BAUD_50;    return WP_TRUE;
    default:    return WP_FALSE;
    }
}

/* Optional 4th endpoint field. OPT-IN ON PURPOSE, and the default stays
   "none" (i.e. exactly the previous behaviour): a great many retro
   serial rigs are wired with a 3-wire cable (TX/RX/GND only). On such a
   cable CTS is never asserted, so with FLOW_HARD selected Bcostat()
   never reports ready and every plat_transport_write would time out --
   a silent default of "hard" would turn a working link into a dead one.
   The caller has to say it wants handshaking, and is thereby asserting
   the cable actually carries RTS/CTS.

   Worth it where the cable does: FLOW_NONE with a polled BIOS AUX device
   has no way to push back on a fast sender, which is survivable for this
   protocol's short CRC-framed request/response traffic (a dropped byte
   costs one frame, and wire.c resyncs) but not for sustained bulk. */
/* "soft" and "both" are DELIBERATELY ABSENT, and their absence is a
   correctness requirement rather than an unfinished case.

   FLOW_SOFT is XON/XOFF: in-band CTRL-S (0x13) and CTRL-Q (0x11)
   (Compendium p.271, Rsconf's own flow table). This protocol's frames
   are binary -- the 4-byte length, the 2-byte sequence and the 2-byte
   CRC all take arbitrary values, so a payload of 17 bytes puts a literal
   0x11 in the length field and roughly one CRC in every 128 contains an
   0x11 or 0x13 byte. Those bytes would be consumed by the UART as flow
   characters and never reach wire.c, which sees a short frame and a CRC
   mismatch. Silent, intermittent, data-dependent corruption -- strictly
   worse than refusing the endpoint outright, and exactly the kind of
   fault that costs days to chase (see this file's own history).

   RTS/CTS is out-of-band, on its own wires, so it carries no such
   hazard. Only "none" and "hard" are offered. */
static wp_bool parse_flow(const char *s, short *out_flow)
{
    if (strcmp(s, "none") == 0) { *out_flow = FLOW_NONE; return WP_TRUE; }
    if (strcmp(s, "hard") == 0) { *out_flow = FLOW_HARD; return WP_TRUE; }
    return WP_FALSE;
}

/* strrchr() bounded by an explicit end, since the fields of the endpoint
   are not individually NUL-terminated and C89 has no strndup to lean on. */
static const char *last_colon_before(const char *s, const char *end)
{
    const char *found = NULL;
    const char *p;

    for (p = s; p < end; p++) {
        if (*p == ':') found = p;
    }
    return found;
}

/* Under plain TOS, AUX is a single global BIOS device and no per-open
   state beyond a non-NULL handle is strictly needed. Under MiNT there
   IS real state: an open file handle on a device node, which must be
   carried to every read/write and closed on the way out.

   WHY THE NODE EXISTS AT ALL. On a real Falcon030 under FreeMiNT, the
   BIOS path simply does not transmit. Measured on the machine: aux: is
   Bconmap device 7, Bconin over it receives perfectly (255 bytes of a
   known pattern, decoded clean), and Bconout over the SAME device moves
   zero bytes while Bcostat reports not-ready 31806, 36126 and 36072
   times across three different Rsconf configurations. Those three
   numbers landing within 1% of each other is the tell: MiNT intercepts
   the BIOS serial calls and routes them through its own driver, and
   Rsconf never reaches the state that driver is gating on -- so all
   three "different" configurations were the same no-op.

   Opening the device node instead and calling Fwrite moved 9863 bytes
   in six seconds on that same machine, with 9865 arriving at the far
   end (the extra two being unrelated boot noise already on the wire).
   Same port, same cable, same baud -- only the path through the OS
   differs.

   This was NOT a handshake problem, though it spent a long time looking
   like one. TIOCMGET on the node reports CTS=1: the wiring is good and
   the handshake is satisfied. Anything in this file's history implying
   a cable fault is superseded by that measurement. */
/* Every transport this file hands out starts with its kind, so the four
   public functions can tell a serial line from a socket. */
enum { TRANSPORT_SERIAL = 1, TRANSPORT_TCP = 2, TRANSPORT_STING = 3 };

typedef struct {
    int     kind;      /* TRANSPORT_SERIAL */
    wp_bool opened;
    short   fd;        /* MiNT device-node handle, or -1 for the BIOS path */
    u32     baud;      /* the line's speed now */
    short   flow;      /* FLOW_NONE or FLOW_HARD, as the endpoint said */
    unsigned char fast; /* which of Rsconf's higher codes work on AUX's
                           port: bit n for code 10+n (fast_codes below) */
    short   old_map;   /* the BIOS device AUX was mapped to before a named
                          port was opened, put back on close; 0 = none */
    wp_bool big_ibuf;  /* AUX's receive buffer is g_aux_ibuf (aux_ibuf_swap) */
} atari_transport;

/* AUX's receive buffer, made bigger while the link is open. TOS keeps
   256 bytes, a quarter of a second at 9600 baud: a reply of a few KB
   (an ODT file) arriving while the program is anywhere but in
   serial_read -- writing a part to disk, a GEM call -- overruns it and
   the frame never completes. TOS 1.04 under Hatari lost every ODT save
   that way; EmuTOS, the test program's usual TOS, happened not to. The
   buffer is swapped in the IOREC with interrupts masked (the MFP's
   receive interrupt writes ibuftl), and TOS's own is put back on close.
   The BIOS path only: a MiNT device node buffers in the kernel. */
#define AUX_IBUF_SIZE 8192
static unsigned char g_aux_ibuf[AUX_IBUF_SIZE];
static _IOREC *g_aux_io;               /* Iorec(0), fetched in user mode */
static wp_bool g_aux_swapped;
static char   *g_aux_old_buf;
static short   g_aux_old_siz, g_aux_old_low, g_aux_old_high;

static long aux_ibuf_swap(void)        /* Supexec'd: supervisor mode */
{
    _IOREC *io = g_aux_io;
    unsigned short sr;

    __asm__ volatile ("movew %%sr,%0\n\toriw #0x0700,%%sr" : "=d" (sr));
    if (!g_aux_swapped) {
        g_aux_old_buf = io->ibuf;
        g_aux_old_siz = io->ibufsiz;
        g_aux_old_low = io->ibuflow;
        g_aux_old_high = io->ibufhi;
        io->ibuf = (char *)g_aux_ibuf;
        io->ibufsiz = (short)AUX_IBUF_SIZE;
        io->ibufhd = 0;
        io->ibuftl = 0;
        io->ibuflow = (short)(AUX_IBUF_SIZE / 4);
        io->ibufhi = (short)(AUX_IBUF_SIZE / 4 * 3);
        g_aux_swapped = WP_TRUE;
    } else {
        io->ibuf = g_aux_old_buf;
        io->ibufsiz = g_aux_old_siz;
        io->ibufhd = 0;
        io->ibuftl = 0;
        io->ibuflow = g_aux_old_low;
        io->ibufhi = g_aux_old_high;
        g_aux_swapped = WP_FALSE;
    }
    __asm__ volatile ("movew %0,%%sr" : : "d" (sr));
    return 0;
}

#define ATARI_NO_NODE ((short)-1)

/* Candidate device nodes, most-likely first, tried only after any path
   given in the endpoint's own <device> field.

   Probed rather than assumed, and both the bare and u:-prefixed spellings
   are listed, because on the real Falcon "/dev/modem2" did NOT open while
   "u:/dev/modem2" did. Naming has never been uniform across MiNT versions
   and kernel serial drivers, and guessing here has already cost this
   project real time once (a device 6 that does not exist on this machine
   at all). */
static const char *const atari_serial_nodes[] = {
    "u:/dev/modem2", "/dev/modem2",
    "u:/dev/modem1", "/dev/modem1",
    "u:/dev/serial2", "/dev/serial2",
    "u:/dev/serial1", "/dev/serial1",
    (const char *)0
};

/* Opens one candidate and confirms it is really MiNT's serial driver
   rather than something that merely happens to open.

   TIOCMGET is the confirmation, and it is a deliberate choice: it is the
   modem-status ioctl, so a node that answers it is unambiguously a
   serial device with MiNT's driver behind it. u:/dev/aux, for instance,
   opens perfectly well on the Falcon and then returns -32 here -- taking
   it would have put us straight back on the path that does not
   transmit. */
static short open_serial_node(const char *path)
{
    long h;
    long bits = 0;

    if (path == (const char *)0 || *path == '\0') return ATARI_NO_NODE;

    h = Fopen(path, 2);          /* read/write */
    if (h < 0) return ATARI_NO_NODE;

    if (Fcntl((short)h, (long)&bits, TIOCMGET) < 0) {
        Fclose((short)h);
        return ATARI_NO_NODE;
    }
    return (short)h;
}

/* Which of Rsconf's higher codes -- 10, 11, 12, 13 for 230400, 115200,
   57600, 38400 -- work on the port AUX is mapped to.

   The RSVF cookie (HSMODEM's RSVF_COO.TXT; TOS 5 sets one too) lists
   ports and their BIOS devices: eight-byte entries -- a pointer, a flag
   byte, a spare, the BIOS device, a spare. Flag bit 7 marks a port (the
   pointer is its name); without it the pointer is NULL, the end, or the
   next list (RSVF_COO.TXT; bit 6 GEMDOS, bit 5 BIOS).
   It promises no speeds. HSMODEM's fast codes depend on the port and the
   machine (its SCC_X.TXT and MFP_X.TXT): on an MFP port (MODEM1,
   SERIAL1) codes 10-13 keep their old meaning, 200 to 110 baud, unless
   RSVE hardware is fitted, which nothing here can see. So a listed port
   is not enough: an earlier version offered 57600 on a TT's MODEM1 and
   set the port to 134 baud (seen on the MiSTer TT core under TOS 5,
   2026-11-22; the HELLO check caught it and fell back).

   By name and machine (_MCH):
     SERIAL2 (a TT's SCC A)            10-13
     MODEM2 (SCC B) on a Falcon or
       Mega STE                        10-13
     MODEM2 on a TT (8 MHz PCLK)       13 only (38400; 76800 and 153600
                                       are codes 15 and 14, not offered)
     anything else                     none: stop at 19200
   The GEMDOS route HSMODEM also offers (Fcntl TIOCOBAUD in bit/s, on a
   port whose entry has the GEMDOS bit) would cover RSVE-fitted MFP
   ports; it needs a GEMDOS handle on the port and is not done.

   Without the cookie nothing is assumed, and Bconmap is not even asked
   (TOS 1 has no XBIOS 44). */
typedef struct {
    const char   *name;
    unsigned char flags, spare1, bios, spare2;
} rsvf_entry;

#define C_RSVF 0x52535646L   /* 'RSVF' */
#define RSVF_PORT 0x80u      /* flag byte bit 7: the entry is a port, not a link */

#define C__MCH 0x5F4D4348L   /* '_MCH' */
#define FAST_ALL  0x0Fu      /* codes 10-13 */
#define FAST_38K4 0x08u      /* code 13 alone */

/* The rule above, given the port's name and _MCH's value (-1 when
   there is no cookie). */
static unsigned char fast_codes(const char *name, long mch)
{
    long family = mch < 0 ? 0 : (mch >> 16);
    wp_bool falcon = (wp_bool)(family == 3);
    wp_bool mega_ste = (wp_bool)(mch == 0x00010010L);
    wp_bool tt = (wp_bool)(family == 2);

    if (name == NULL) return 0;
    if (strcmp(name, "SERIAL2") == 0) return FAST_ALL;
    if (strcmp(name, "MODEM2") == 0) {
        if (falcon || mega_ste) return FAST_ALL;
        if (tt) return FAST_38K4;
    }
    return 0;
}

static unsigned char aux_fast_codes(void)
{
    long v = 0, mch = -1;
    const rsvf_entry *e;
    long dev;
    int guard;

    if (Getcookie(C_RSVF, &v) != C_FOUND || v == 0) return 0;
    if (Getcookie(C__MCH, &mch) != C_FOUND) mch = -1;
    dev = Bconmap(-1);                   /* the device AUX is mapped to now */
    /* Flag bit 7 set: a port, its name at `name`. Clear: NULL ends the
       list, anything else is the next list's address (HSMODEM's DRVIN
       chains lists when drivers add ports). The guard bounds a broken
       or circular cookie. */
    for (e = (const rsvf_entry *)v, guard = 0; guard < 64; guard++) {
        if ((e->flags & RSVF_PORT) == 0) {
            if (e->name == NULL) break;
            e = (const rsvf_entry *)e->name;
            continue;
        }
        if ((long)e->bios == dev) return fast_codes(e->name, mch);
        e++;
    }
    return 0;
}

/* ------------------------------------------------------------------ */
/* Choosing a port (M21 T21.7)                                          */
/* ------------------------------------------------------------------ */

/* The ports beyond AUX are BIOS devices 6 and up, and Bconmap(dev) makes
   one of them AUX -- after which Rsconf, Bconin and the rest all mean
   it (Compendium, "Serial Port Mapping"). Which device is which port
   depends on the machine:

     device   Mega STE             TT030                Falcon030
       6      Modem 1 (ST MFP)     Modem 1 (ST MFP)     --
       7      Modem 2 (SCC B)      Modem 2 (SCC B)      Modem (SCC B)
       8      Serial/LAN (SCC A)   Serial 1 (TT MFP)    LAN (SCC A)
       9      --                   Serial 2/LAN (SCC A) --

   The RSVF cookie, where there is one, names them itself (HSMODEM's
   MODEM1, MODEM2, SERIAL1, SERIAL2, LAN) and is believed first; without
   it the table above supplies the names, in HSMODEM's spelling so that
   fast_codes reads both alike. Bconmap exists only from TOS 1.02 on,
   and Bconmap(0) answers 0 where it does (44, its own opcode, where it
   does not); a machine without it has only AUX, offered as "aux". The
   test leans on the cookie jar first: a machine without _MCH is a TOS
   1.0x ST, whose one port is AUX either way, and XBIOS 44 is never
   asked of it. Falcon TOS 4.00-4.04 cannot reach a mapped device other
   than its default without Atari's FPATCH2.PRG (Compendium, Bconmap's
   caveats) -- its default, the modem port, needs no mapping. */
#define RSVF_BIOS 0x20u      /* flag byte bit 5: reachable through the BIOS */
#define MAX_MAPPED 8

typedef struct { const char *name; short bios; } atari_port;

static wp_bool have_bconmap(long *mch)
{
    if (Getcookie(C__MCH, mch) != C_FOUND) { *mch = -1; return WP_FALSE; }
    return (wp_bool)(Bconmap(0) == 0);
}

/* The ports, by RSVF or else by machine; their count. */
static u32 atari_ports(atari_port *out, u32 cap, long mch)
{
    static const char *const k_tt[] = { "MODEM1", "MODEM2", "SERIAL1", "SERIAL2" };
    static const char *const k_mste[] = { "MODEM1", "MODEM2", "SERIAL2" };
    long v = 0, family = mch >> 16;
    const rsvf_entry *e;
    u32 n = 0, i;
    int guard;

    if (Getcookie(C_RSVF, &v) == C_FOUND && v != 0) {
        for (e = (const rsvf_entry *)v, guard = 0; guard < 64 && n < cap; guard++) {
            if ((e->flags & RSVF_PORT) == 0) {
                if (e->name == NULL) break;
                e = (const rsvf_entry *)e->name;
                continue;
            }
            if ((e->flags & RSVF_BIOS) != 0 && e->bios >= 6 && e->name != NULL) {
                out[n].name = e->name;
                out[n].bios = (short)e->bios;
                n++;
            }
            e++;
        }
        if (n > 0) return n;
    }
    if (family == 2) {
        for (i = 0; i < 4 && n < cap; i++) { out[n].name = k_tt[i]; out[n].bios = (short)(6 + i); n++; }
    } else if (family == 3) {
        if (n < cap) { out[n].name = "MODEM2"; out[n].bios = 7; n++; }
        if (n < cap) { out[n].name = "LAN"; out[n].bios = 8; n++; }
    } else if (mch == 0x00010010L) {
        for (i = 0; i < 3 && n < cap; i++) { out[n].name = k_mste[i]; out[n].bios = (short)(6 + i); n++; }
    } else if (n < cap) {
        out[n].name = "MODEM1"; out[n].bios = 6; n++;
    }
    return n;
}

static char up_char(char c) { return (char)(c >= 'a' && c <= 'z' ? c - 'a' + 'A' : c); }

/* Case-blind, `b` bounded by its length. */
static wp_bool same_name(const char *a, const char *b, u32 blen)
{
    u32 i;
    for (i = 0; i < blen; i++) {
        if (a[i] == '\0' || up_char(a[i]) != up_char(b[i])) return WP_FALSE;
    }
    return (wp_bool)(a[blen] == '\0');
}

static void port_label(const char *name, long mch, char *out)
{
    static const struct { const char *name, *label; } k[] = {
        { "MODEM1", "Modem 1" }, { "MODEM2", "Modem 2" },
        { "SERIAL1", "Serial 1" }, { "SERIAL2", "Serial 2" }, { "LAN", "LAN" }
    };
    const char *l = name;
    u32 i;

    for (i = 0; i < (u32)(sizeof(k) / sizeof(k[0])); i++)
        if (strcmp(name, k[i].name) == 0) l = k[i].label;
    if ((mch >> 16) == 3 && strcmp(name, "MODEM2") == 0) l = "Modem";   /* the Falcon has one */
    if (mch == 0x00010010L && strcmp(name, "SERIAL2") == 0) l = "Serial/LAN";
    strncpy(out, l, PLAT_PORT_LABEL_MAX - 1);
    out[PLAT_PORT_LABEL_MAX - 1] = '\0';
}

u32 plat_serial_ports(plat_serial_port *out, u32 cap)
{
    atari_port ports[MAX_MAPPED];
    long mch, now;
    u32 i, n;

    if (cap == 0) return 0;
    if (!have_bconmap(&mch)) {
        strcpy(out[0].name, "aux");
        strcpy(out[0].label, "Modem");
        out[0].flags = PLAT_PORT_CURRENT;
        return 1;
    }
    n = atari_ports(ports, MAX_MAPPED, mch);
    now = Bconmap(-1);
    for (i = 0; i < n && i < cap; i++) {
        strncpy(out[i].name, ports[i].name, PLAT_PORT_NAME_MAX - 1);
        out[i].name[PLAT_PORT_NAME_MAX - 1] = '\0';
        port_label(ports[i].name, mch, out[i].label);
        out[i].flags = (u8)((long)ports[i].bios == now ? PLAT_PORT_CURRENT : 0);
    }
    return i;
}

/* The BIOS device of a named port; 0 if this machine has none by that
   name (or no Bconmap). */
static short port_device(const char *name, u32 len)
{
    atari_port ports[MAX_MAPPED];
    long mch;
    u32 i, n;

    if (!have_bconmap(&mch)) return 0;
    n = atari_ports(ports, MAX_MAPPED, mch);
    for (i = 0; i < n; i++)
        if (same_name(ports[i].name, name, len)) return ports[i].bios;
    return 0;
}

static wp_bool is_port_word(const char *name, u32 len)
{
    static const char *const k[] = { "MODEM1", "MODEM2", "SERIAL1", "SERIAL2", "LAN" };
    u32 i;
    for (i = 0; i < (u32)(sizeof(k) / sizeof(k[0])); i++)
        if (same_name(k[i], name, len)) return WP_TRUE;
    return WP_FALSE;
}

static void serial_rates_for(unsigned char fast, wp_bool hard, u32 *rates, u32 cap, u32 *n,
                             u32 *hard_from);

u32 plat_serial_port_speeds(const char *name, u32 *rates, u32 cap, u32 *hard_from)
{
    long mch, v = 0;
    unsigned char fast = 0;
    u32 n = 0, len = (u32)strlen(name);

    if (hard_from) *hard_from = 0;
    if (same_name("aux", name, len)) {
        fast = aux_fast_codes();
    } else {
        if (port_device(name, len) == 0) return 0;
        (void)have_bconmap(&mch);
        if (Getcookie(C_RSVF, &v) == C_FOUND && v != 0) {
            char up[PLAT_PORT_NAME_MAX];
            u32 i;
            for (i = 0; i < len && i < PLAT_PORT_NAME_MAX - 1; i++) up[i] = up_char(name[i]);
            up[i] = '\0';
            fast = fast_codes(up, mch);
        }
    }
    serial_rates_for(fast, WP_TRUE, rates, cap, &n, hard_from);
    return n;
}

static wp_status serial_open(const char *endpoint, u32 connect_timeout_ms,
                             plat_transport **out)
{
    atari_transport *t;
    const char *rest;
    const char *colon;
    const char *baud_end;
    short baud_idx;
    short flow;

    WP_UNUSED(connect_timeout_ms); /* Rsconf takes effect immediately --
                                       there is no connection handshake
                                       at this layer, unlike a TCP dial */

    if (strncmp(endpoint, "serial:", 7) != 0) return WP_UNSUPPORTED;
    rest = endpoint + 7;

    /* The trailing field is consumed as <flow> ONLY if it actually spells
       a flow keyword. That keeps every previously valid endpoint parsing
       to the identical result -- including a <device> containing colons,
       which the old strrchr() form accepted ("serial:a:b:9600" still
       means device "a:b", baud 9600, and not a device "a" with a bogus
       flow of "9600"). */
    flow = FLOW_NONE;
    baud_end = rest + strlen(rest);
    colon = strrchr(rest, ':');
    if (colon != NULL && parse_flow(colon + 1, &flow)) {
        baud_end = colon;
    }

    colon = last_colon_before(rest, baud_end);
    if (colon == NULL || colon == rest) return WP_ERR; /* need a non-empty <device> */
    if (!parse_baud(colon + 1, baud_end, &baud_idx)) return WP_ERR;

    /* A named port (MODEM2, SERIAL2, ...) becomes AUX for as long as
       the link is open; "aux", a path, or any other word keeps AUX as it
       is, the meaning <device> always had. A port word this machine does
       not have is refused rather than quietly taken to mean AUX. */
    {
        u32 devlen = (u32)(colon - rest);
        short dev = port_device(rest, devlen);

        if (dev == 0 && is_port_word(rest, devlen)) return WP_ERR;
        t = (atari_transport *)mem_alloc((u32)sizeof(atari_transport));
        if (t == NULL) return WP_NOMEM;
        t->old_map = 0;
        if (dev != 0) {
            long was = Bconmap(-1);
            if (was != (long)dev) {
                (void)Bconmap(dev);
                t->old_map = (short)was;
            }
        }
    }
    t->kind = TRANSPORT_SERIAL;
    t->opened = WP_TRUE;
    t->fd = ATARI_NO_NODE;
    t->flow = flow;
    t->baud = 0;
    t->big_ibuf = WP_FALSE;
    {
        const char *d = colon + 1;
        while (d < baud_end) t->baud = t->baud * 10u + (u32)(*d++ - '0');
    }
    t->fast = aux_fast_codes();

    /* 8N1, async /16 clock, receiver enabled, flow control as requested
       by the endpoint (FLOW_NONE unless asked otherwise).
       RS_INQUIRE (-1) for tsr/scr means "leave unchanged" -- the same
       -1-means-inquire/no-change idiom mint/ostruct.h uses consistently
       elsewhere (SERIAL_NOCHANGE, DISK_NOCHANGE, PRT_INQUIRE, ...);
       there is no documented transmit-side bit list on this system to
       set explicitly (docs/atari-platform.md). */
    Rsconf(baud_idx, flow,
           (short)(RS_8BITS | RS_1STOP | RS_CLK16),
           RS_RECVENABLE,
           (short)RS_INQUIRE, (short)RS_INQUIRE);

    /* Rsconf above is kept EXACTLY as it was, and runs on every machine
       including the ones that then go on to use a device node. It is
       what configures the hardware (baud, word shape, flow) and it is
       the only configuration path that exists under plain TOS. The node,
       when one is found, changes only how bytes are moved afterwards --
       it is not an alternative way to configure the port, and deciding
       baud twice through two different layers is exactly the kind of
       half-applied state this file has been bitten by before.

       Preferring a caller-named path lets an endpoint address a
       specific port on a machine with more than one ("serial:u:/dev/
       modem1:9600"), which the <device> field previously had no effect
       at all on. A device that is not a path keeps its old meaning of
       "ignored", so every endpoint that worked before still parses and
       behaves identically. */
    {
        int i;
        char devbuf[64];
        u32 devlen = (u32)(colon - rest);

        if (devlen > 0 && devlen < (u32)sizeof(devbuf)) {
            wp_bool looks_like_path = WP_FALSE;
            for (i = 0; i < (int)devlen; i++) {
                devbuf[i] = rest[i];
                if (rest[i] == '/') looks_like_path = WP_TRUE;
            }
            devbuf[devlen] = '\0';
            if (looks_like_path) {
                t->fd = open_serial_node(devbuf);
            } else if (is_port_word(devbuf, devlen) && devlen + 7 < (u32)sizeof(devbuf)) {
                /* The chosen port's own node: u:/dev/modem2 for MODEM2. */
                char node[64];
                u32 k;
                memcpy(node, "u:/dev/", 7);
                for (k = 0; k < devlen; k++)
                    node[7 + k] = (char)(devbuf[k] >= 'A' && devbuf[k] <= 'Z' ? devbuf[k] - 'A' + 'a' : devbuf[k]);
                node[7 + devlen] = '\0';
                t->fd = open_serial_node(node);
                if (t->fd == ATARI_NO_NODE) t->fd = open_serial_node(node + 2);
            }
        }

        for (i = 0; t->fd == ATARI_NO_NODE && atari_serial_nodes[i] != (const char *)0; i++) {
            t->fd = open_serial_node(atari_serial_nodes[i]);
        }
    }

    if (t->fd == ATARI_NO_NODE && !g_aux_swapped) {
        g_aux_io = (_IOREC *)Iorec(0);
        (void)Supexec(aux_ibuf_swap);
        t->big_ibuf = WP_TRUE;
    }
    *out = (plat_transport *)t;
    return WP_OK;
}

/* Bconstat(DEV_AUX) is a non-blocking "is a byte ready" poll; Bconin
   only blocks if called without checking that first. Waits up to
   timeout_ms for the FIRST byte (matching platform.h's documented
   contract), then drains whatever else is immediately available (no
   further waiting) up to out_cap -- Bconin only ever returns one byte
   per call, unlike a socket read(), so draining here means callers
   assembling a multi-byte frame (offload/transport/wire.c) need fewer
   plat_transport_read round trips than a strict one-byte-per-call
   implementation would cost them. */
static wp_status serial_read(plat_transport *t, u8 *out, u32 out_cap,
                             u32 timeout_ms, u32 *out_len)
{
    atari_transport *at = (atari_transport *)t;
    u32 t0;
    u32 n = 0;

    if (out_len) *out_len = 0;
    if (out_cap == 0) return WP_OK;

    t0 = plat_ticks_ms();

    /* Node path: Finstat is the non-blocking "how many bytes are
       waiting" poll, so Fread is only ever asked for bytes that are
       already there and can never block past the caller's deadline.
       That matters more than it looks: a bare Fread on a tty would
       block indefinitely, which platform.h's contract forbids and which
       would hang the UI -- the exact failure the offload rules call out
       ("Timeouts never hang the UI"). */
    if (at != NULL && at->fd != ATARI_NO_NODE) {
        long avail, got;

        for (;;) {
            avail = Finstat(at->fd);
            if (avail > 0) break;
            if (avail < 0) return WP_ERR;
            if (PLAT_TICKS_PASSED(t0, timeout_ms)) return WP_TIMEOUT;
        }
        if (avail > (long)out_cap) avail = (long)out_cap;
        got = Fread(at->fd, avail, out);
        if (got < 0) return WP_ERR;
        if (out_len) *out_len = (u32)got;
        return WP_OK;
    }

    while (Bconstat(DEV_AUX) == 0) {
        if (PLAT_TICKS_PASSED(t0, timeout_ms)) return WP_TIMEOUT;
    }

    while (n < out_cap && Bconstat(DEV_AUX) != 0) {
        out[n++] = (u8)(Bconin(DEV_AUX) & 0xFF);
    }

    if (out_len) *out_len = n;
    return WP_OK;
}

/* Bcostat(DEV_AUX) is the transmit-side non-blocking "ok to send"
   poll, mirroring Bconstat. Each byte gets its own fresh timeout_ms
   budget, matching platform/host/transport_host.c's per-poll-call
   convention for plat_transport_write. */
static wp_status serial_write(plat_transport *t, const u8 *data, u32 len,
                              u32 timeout_ms)
{
    atari_transport *at = (atari_transport *)t;
    u32 i;

    /* Node path: Fwrite may legitimately accept fewer bytes than asked
       when the driver's output buffer is full, so loop on progress. The
       deadline is refreshed whenever bytes actually move, which keeps
       the per-byte budget of the BIOS path below rather than imposing
       one flat timeout on an arbitrarily long frame. A write that
       returns 0 repeatedly is genuinely stalled, and only that runs the
       clock down. */
    if (at != NULL && at->fd != ATARI_NO_NODE) {
        u32 done = 0;
        u32 t0 = plat_ticks_ms();

        while (done < len) {
            long w = Fwrite(at->fd, (long)(len - done), data + done);

            if (w < 0) return WP_ERR;
            if (w == 0) {
                if (PLAT_TICKS_PASSED(t0, timeout_ms)) return WP_TIMEOUT;
                continue;
            }
            done += (u32)w;
            t0 = plat_ticks_ms();
        }
        return WP_OK;
    }

    for (i = 0; i < len; i++) {
        u32 t0 = plat_ticks_ms();

        while (Bcostat(DEV_AUX) == 0) {
            if (PLAT_TICKS_PASSED(t0, timeout_ms)) return WP_TIMEOUT;
        }
        Bconout(DEV_AUX, data[i]);
    }
    return WP_OK;
}

static void serial_close(plat_transport *t)
{
    atari_transport *at = (atari_transport *)t;

    if (at != NULL && at->big_ibuf && g_aux_swapped) {
        g_aux_io = (_IOREC *)Iorec(0);
        (void)Supexec(aux_ibuf_swap);
    }
    if (at != NULL && at->fd != ATARI_NO_NODE) Fclose(at->fd);
    if (at != NULL && at->old_map >= 6) (void)Bconmap(at->old_map);
    mem_free(t);
}

/* ------------------------------------------------------------------ */
/* tcp:<host>:<port> over MiNTnet                                       */
/* ------------------------------------------------------------------ */

#ifdef RP_ATARI_TCP
/* MiNT's own sockets, through mintlib's BSD calls -- which exist in the
   library on any build but in the system only under MiNT, so the MiNT
   cookie is the gate and nothing socket-shaped is called without it. The
   socket is non-blocking and every wait is a select() with the caller's
   timeout. A dotted address ("192.168.1.10") is taken as it is; only a
   real name goes to the resolver, and THAT CAN BLOCK past any timeout
   (gethostbyname has none) when the configured DNS server is
   unreachable. A peer that has gone away makes send() raise SIGPIPE,
   whose default action under MiNT ends the program, and mintlib has no
   MSG_NOSIGNAL: so the first connection sets SIGPIPE to ignored if it is
   still at its default (a program's own handler is left alone), and the
   write sees EPIPE -- WP_ERR, as platform.h promises. (STinG, the other
   TCP stack an ST may run, has an API of its own: see the next section.) */
typedef struct {
    int kind;          /* TRANSPORT_TCP */
    int fd;
} atari_tcp;

static wp_bool have_mint(void)
{
    long v = 0;

    return Getcookie(C_MiNT, &v) == C_FOUND;
}

/* Wait until fd is readable (want_write 0) or writable (1), up to ms.
   1 ready, 0 timed out, -1 failed. */
static int tcp_wait(int fd, int want_write, u32 ms)
{
    u32 t0 = plat_ticks_ms();

    for (;;) {
        fd_set set;
        struct timeval tv;
        u32 left = ms - PLAT_TICKS_SINCE(t0);
        int r;

        if (PLAT_TICKS_PASSED(t0, ms)) left = 0;
        FD_ZERO(&set);
        FD_SET(fd, &set);
        tv.tv_sec = (long)(left / 1000u);
        tv.tv_usec = (long)((left % 1000u) * 1000u);
        r = select(fd + 1, want_write ? NULL : &set, want_write ? &set : NULL, NULL, &tv);
        if (r < 0 && errno == EINTR && !PLAT_TICKS_PASSED(t0, ms))
            continue;               /* a signal: wait out what is left */
        return r > 0 ? 1 : (r == 0 ? 0 : -1);
    }
}

static void ignore_sigpipe_once(void)
{
    static wp_bool done = WP_FALSE;
    void (*old)(int);

    if (done) return;
    done = WP_TRUE;
    old = signal(SIGPIPE, SIG_IGN);
    if (old != SIG_DFL && old != SIG_ERR)
        signal(SIGPIPE, old);       /* the program has its own: keep it */
}

static wp_status tcp_open(const char *hostport, u32 connect_timeout_ms,
                          plat_transport **out)
{
    char host[128];
    const char *colon = strrchr(hostport, ':');
    struct hostent *he;
    struct sockaddr_in sa;
    atari_tcp *t;
    long port = 0;
    const char *p;
    size_t n;
    int err = 0;
    socklen_t errlen = (socklen_t)sizeof(err);

    if (!have_mint()) return WP_UNSUPPORTED;
    memset(&sa, 0, sizeof(sa));
    if (colon == NULL || colon == hostport) return WP_ERR;
    n = (size_t)(colon - hostport);
    if (n >= sizeof(host)) return WP_ERR;
    memcpy(host, hostport, n);
    host[n] = '\0';
    for (p = colon + 1; *p >= '0' && *p <= '9' && port <= 65535L; p++)
        port = port * 10 + (*p - '0');
    if (*p != '\0' || port <= 0 || port > 65535L) return WP_ERR;

    {
        /* numbers first: a LAN address never touches the resolver */
        unsigned long a = inet_addr(host);

        if (a == (unsigned long)INADDR_NONE) {
            he = gethostbyname(host);
            if (he == NULL || he->h_length != 4) return WP_ERR;
            memcpy(&a, he->h_addr, 4);
        }
        memcpy(&sa.sin_addr, &a, 4);
    }

    t = (atari_tcp *)mem_alloc((u32)sizeof(atari_tcp));
    if (t == NULL) return WP_NOMEM;
    t->kind = TRANSPORT_TCP;
    t->fd = socket(AF_INET, SOCK_STREAM, 0);
    if (t->fd < 0) {
        mem_free(t);
        /* MiNT without a network stack loaded */
        return errno == ENOSYS || errno == EINVAL ? WP_UNSUPPORTED : WP_ERR;
    }
    fcntl(t->fd, F_SETFL, fcntl(t->fd, F_GETFL, 0) | O_NONBLOCK);
    ignore_sigpipe_once();

    sa.sin_family = AF_INET;
    sa.sin_port = htons((unsigned short)port);
    if (connect(t->fd, (struct sockaddr *)&sa, sizeof(sa)) < 0) {
        if (errno != EINPROGRESS ||
            tcp_wait(t->fd, 1, connect_timeout_ms) != 1 ||
            getsockopt(t->fd, SOL_SOCKET, SO_ERROR, &err, &errlen) < 0 ||
            err != 0) {
            close(t->fd);
            mem_free(t);
            return WP_ERR;
        }
    }
    *out = (plat_transport *)t;
    return WP_OK;
}

/* platform.h: wait up to timeout_ms for the first byte, then hand back
   what is there; bytes sent before a close come first (recv returns them
   before it returns 0), and WP_ERR only once none are left. */
static wp_status tcp_read(atari_tcp *t, u8 *out, u32 out_cap, u32 timeout_ms,
                          u32 *out_len)
{
    int w = tcp_wait(t->fd, 0, timeout_ms);
    long n;

    if (w == 0) return WP_TIMEOUT;
    if (w < 0) return WP_ERR;
    n = recv(t->fd, out, (size_t)out_cap, 0);
    if (n < 0) return errno == EAGAIN ? WP_TIMEOUT : WP_ERR;
    if (n == 0) return WP_ERR;          /* closed, and nothing left */
    if (out_len) *out_len = (u32)n;
    return WP_OK;
}

/* platform.h: WP_TIMEOUT means no progress for timeout_ms -- each wait
   starts again after bytes go out. */
static wp_status tcp_write(atari_tcp *t, const u8 *data, u32 len, u32 timeout_ms)
{
    u32 done = 0;

    while (done < len) {
        int w = tcp_wait(t->fd, 1, timeout_ms);
        long n;

        if (w == 0) return WP_TIMEOUT;
        if (w < 0) return WP_ERR;
        n = send(t->fd, data + done, (size_t)(len - done), 0);
        if (n < 0) {
            if (errno == EAGAIN) continue;
            return WP_ERR;
        }
        done += (u32)n;
    }
    return WP_OK;
}
#endif /* RP_ATARI_TCP */

/* ------------------------------------------------------------------ */
/* tcp:<host>:<port> over STinG                                         */
/* ------------------------------------------------------------------ */

#ifndef RP_ATARI_NO_STING
/* STinG (and STiK before it) puts a pointer in the cookie jar under
   'STiK' to a driver list: the 10-byte magic "STiKmagic", then a
   function that hands out a layer's function table by name. The TCP
   layer is "TRANSPORT_TCPIP"; its table is three strings (module,
   author, version) followed by function pointers in a fixed order,
   of which this uses seven. The indices below are that order (STinG's
   dev-kit, TRANSPRT.H, struct tpl).

   THE CALLING CONVENTION IS PURE C's, not GCC's: an int argument is
   one 16-bit word on the stack, and d2 is a scratch register, where
   GCC expects it kept. So nothing here calls STinG directly. Each call
   lays its arguments out exactly as they go on the stack (a packed
   struct, words and longs in order) and goes through sting_call, which
   pushes them, keeps d2, and hands back d0. A 16-bit result is in d0's
   low word.

   A port must be switched on (STinG's STNGPORT.CPX, or a STING.INF set
   up that way) before anything can connect; this does not switch ports
   itself, because it cannot know which port the user's route uses. */

#define STING_COOKIE   0x5354694BL     /* 'STiK' */
#define STING_TPL_TCP_OPEN       7
#define STING_TPL_TCP_CLOSE      8
#define STING_TPL_TCP_SEND       9
#define STING_TPL_TCP_WAIT_STATE 10
#define STING_TPL_CNBYTE_COUNT   16
#define STING_TPL_CNGET_BLOCK    19
#define STING_TPL_RESOLVE        21
#define STING_TCP_ESTABLISHED    4
#define STING_E_OBUFFULL        (-1)
#define STING_E_NODATA          (-2)
#define STING_E_EOF             (-3)
#define STING_OBUF              4096    /* our send buffer in STinG */
#define STING_CHUNK             1024    /* never more than this per TCP_send */

#define RP_STR2(x) #x
#define RP_STR(x) RP_STR2(x)
#define RP_SYM(n) RP_STR(__USER_LABEL_PREFIX__) #n

/* long sting_call(void *fn, const void *args, long nbytes): push nbytes
   (even) of args, last word first, call fn, pop, return d0. d2 and a2
   are saved; a2 carries the byte count across the call (Pure C keeps
   a2..a6 and d3..d7). */
long sting_call(void *fn, const void *args, long nbytes);
__asm__(
    "\t.text\n"
    "\t.even\n"
    "\t.globl\t" RP_SYM(sting_call) "\n"
    RP_SYM(sting_call) ":\n"
    "\tmoveml\t%d2/%a2,%sp@-\n"
    "\tmoveal\t%sp@(12),%a0\n"
    "\tmoveal\t%sp@(16),%a1\n"
    "\tmoveal\t%sp@(20),%a2\n"
    "\tmovel\t%a2,%d1\n"
    "\taddal\t%d1,%a1\n"
    "\tbras\t2f\n"
    "1:\tmovew\t%a1@-,%sp@-\n"
    "2:\tsubql\t#2,%d1\n"
    "\tbges\t1b\n"
    "\tjsr\t%a0@\n"
    "\taddal\t%a2,%sp\n"
    "\tmoveml\t%sp@+,%d2/%a2\n"
    "\trts\n");

typedef struct {
    int   kind;        /* TRANSPORT_STING */
    short cn;          /* STinG connection handle */
} atari_sting;

static long  g_sting_list;     /* the cookie's value, read in supervisor mode */
static void **g_sting_tpl;     /* TRANSPORT_TCPIP's table, or NULL */
static wp_bool g_sting_yield;  /* a multitasking OS is there: Syield in waits */

static long sting_read_cookie(void)
{
    long *jar = *(long **)0x5A0L;

    g_sting_list = 0;
    g_sting_yield = WP_FALSE;
    if (jar == NULL) return 0;
    for (; jar[0] != 0; jar += 2) {
        if (jar[0] == STING_COOKIE) g_sting_list = jar[1];
        if (jar[0] == 0x4D694E54L || jar[0] == 0x4D616758L)  /* 'MiNT', 'MagX' */
            g_sting_yield = WP_TRUE;
    }
    return 0;
}

/* The TCP layer's function table, found once and kept; NULL when STinG
   is not loaded. */
static void **sting_tpl(void)
{
    struct { const char *name; } __attribute__((packed)) a;
    const char *list;
    long tab;

    if (g_sting_tpl != NULL) return g_sting_tpl;
    Supexec(sting_read_cookie);
    list = (const char *)g_sting_list;
    if (list == NULL || memcmp(list, "STiKmagic", 10) != 0) return NULL;
    a.name = "TRANSPORT_TCPIP";
    tab = sting_call(*(void **)(list + 10), &a, (long)sizeof(a));
    if (tab == 0) return NULL;
    g_sting_tpl = (void **)tab + 3;    /* past module, author, version */
    return g_sting_tpl;
}

static short sting_byte_count(short cn)
{
    struct { short cn; } __attribute__((packed)) a;

    a.cn = cn;
    return (short)sting_call(g_sting_tpl[STING_TPL_CNBYTE_COUNT], &a, (long)sizeof(a));
}

static void sting_close_cn(short cn)
{
    struct { short cn; short timeout; short *result; } __attribute__((packed)) a;

    /* Up to 2 s for the FIN exchange (0 does not mean "no wait"): a close
       against a peer that has gone away therefore pauses that long, which
       is the price of not dropping data still in flight to a live one. */
    a.cn = cn;
    a.timeout = 2;
    a.result = NULL;
    (void)sting_call(g_sting_tpl[STING_TPL_TCP_CLOSE], &a, (long)sizeof(a));
}

/* "a.b.c.d" into a host-order address; 0 when it is not one. */
static unsigned long sting_dotted(const char *s)
{
    unsigned long ip = 0, part;
    int i;

    for (i = 0; i < 4; i++) {
        if (*s < '0' || *s > '9') return 0;
        for (part = 0; *s >= '0' && *s <= '9'; s++) {
            part = part * 10 + (unsigned long)(*s - '0');
            if (part > 255) return 0;
        }
        ip = (ip << 8) | part;
        if (i < 3 && *s++ != '.') return 0;
    }
    return *s == '\0' ? ip : 0;
}

static wp_status sting_open(const char *hostport, u32 connect_timeout_ms,
                            plat_transport **out)
{
    char host[128];
    const char *colon = strrchr(hostport, ':');
    const char *p;
    long port = 0;
    unsigned long ip;
    size_t n;
    short cn, r;
    atari_sting *t;

    if (sting_tpl() == NULL) return WP_UNSUPPORTED;
    if (colon == NULL || colon == hostport) return WP_ERR;
    n = (size_t)(colon - hostport);
    if (n >= sizeof(host)) return WP_ERR;
    memcpy(host, hostport, n);
    host[n] = '\0';
    for (p = colon + 1; *p >= '0' && *p <= '9' && port <= 65535L; p++)
        port = port * 10 + (*p - '0');
    if (*p != '\0' || port <= 0 || port > 65535L) return WP_ERR;

    /* numbers first: a LAN address never touches the resolver, which
       (as under MiNTnet) has no timeout of its own */
    ip = sting_dotted(host);
    if (ip == 0) {
        struct { const char *dn; char **real; unsigned long *list; short len; }
            __attribute__((packed)) a;

        a.dn = host;
        a.real = NULL;
        a.list = &ip;
        a.len = 1;
        if ((short)sting_call(g_sting_tpl[STING_TPL_RESOLVE], &a, (long)sizeof(a)) <= 0
         || ip == 0)
            return WP_ERR;
    }

    {
        struct { unsigned long host; unsigned short port, tos, obsize; }
            __attribute__((packed)) a;

        a.host = ip;
        a.port = (unsigned short)port;
        a.tos = 0;
        a.obsize = STING_OBUF;
        cn = (short)sting_call(g_sting_tpl[STING_TPL_TCP_OPEN], &a, (long)sizeof(a));
    }
    if (cn < 0) return WP_ERR;

    {
        /* TCP_wait_state counts in seconds; round the caller's ms up */
        struct { short cn, state, timeout; } __attribute__((packed)) a;
        u32 secs = (connect_timeout_ms + 999u) / 1000u;

        if (secs < 1) secs = 1;
        if (secs > 32767u) secs = 32767u;
        a.cn = cn;
        a.state = STING_TCP_ESTABLISHED;
        a.timeout = (short)secs;
        r = (short)sting_call(g_sting_tpl[STING_TPL_TCP_WAIT_STATE], &a, (long)sizeof(a));
    }
    if (r < 0) {
        sting_close_cn(cn);
        return WP_ERR;
    }

    t = (atari_sting *)mem_alloc((u32)sizeof(atari_sting));
    if (t == NULL) {
        sting_close_cn(cn);
        return WP_NOMEM;
    }
    t->kind = TRANSPORT_STING;
    t->cn = cn;
    *out = (plat_transport *)t;
    return WP_OK;
}

/* platform.h's read contract, as tcp_read above: wait for the first
   byte, hand back what is there; what arrived before the close comes
   first, WP_ERR once nothing is left. */
static wp_status sting_read(atari_sting *t, u8 *out, u32 out_cap, u32 timeout_ms,
                            u32 *out_len)
{
    u32 t0 = plat_ticks_ms();
    short n;

    for (;;) {
        n = sting_byte_count(t->cn);
        if (n > 0) break;
        if (n == STING_E_EOF) return WP_ERR;
        if (n != 0 && n != STING_E_NODATA) return WP_ERR;
        if (PLAT_TICKS_PASSED(t0, timeout_ms)) return WP_TIMEOUT;
        if (g_sting_yield) (void)Syield();   /* plain TOS has no Syield */
    }
    if ((u32)n > out_cap) n = (short)(out_cap > 32767u ? 32767u : out_cap);
    {
        struct { short cn; void *buf; short len; } __attribute__((packed)) a;

        a.cn = t->cn;
        a.buf = out;
        a.len = n;
        n = (short)sting_call(g_sting_tpl[STING_TPL_CNGET_BLOCK], &a, (long)sizeof(a));
    }
    if (n <= 0) return n == STING_E_NODATA ? WP_TIMEOUT : WP_ERR;
    if (out_len) *out_len = (u32)n;
    return WP_OK;
}

/* TCP_send takes a block whole or refuses it (E_OBUFFULL) when it does
   not fit what is free of the send buffer, so blocks stay well under
   that buffer, and a refusal is waited out. WP_TIMEOUT means no progress
   for timeout_ms, as platform.h says. */
static wp_status sting_write(atari_sting *t, const u8 *data, u32 len, u32 timeout_ms)
{
    u32 done = 0, t0 = plat_ticks_ms();

    while (done < len) {
        struct { short cn; const void *buf; short len; } __attribute__((packed)) a;
        u32 part = len - done;
        short r;

        if (part > STING_CHUNK) part = STING_CHUNK;
        a.cn = t->cn;
        a.buf = data + done;
        a.len = (short)part;
        r = (short)sting_call(g_sting_tpl[STING_TPL_TCP_SEND], &a, (long)sizeof(a));
        if (r == STING_E_OBUFFULL) {
            if (PLAT_TICKS_PASSED(t0, timeout_ms)) return WP_TIMEOUT;
            if (g_sting_yield) (void)Syield();
            continue;
        }
        if (r < 0) return WP_ERR;
        done += part;
        t0 = plat_ticks_ms();
    }
    return WP_OK;
}
#endif /* RP_ATARI_NO_STING */

/* ------------------------------------------------------------------ */
/* Line speed (platform.h)                                               */
/* ------------------------------------------------------------------ */

/* Fastest first. The MFP's own ceiling is 19200 (Timer D); the RSVF
   rates need the port to take them (aux_fast_codes), and the two
   fastest need RTS/CTS as well --
   the endpoint's ":hard" -- because at 115200 the SCC's buffer fills
   faster than a busy machine empties it, and without the handshake the
   overflow is lost (tos4x measured 4 bytes in 900 under Hatari). The
   MiNT device-node path offers nothing: its speed is the driver's
   (TIOCOBAUD), not Rsconf's, and that is not done yet. */
typedef struct { u32 baud; short code; unsigned char needs_rsvf, needs_hard; } atari_rate;
static const atari_rate k_atari_rates[] = {
    { 230400uL, 10, 1, 1 },
    { 115200uL, 11, 1, 1 },
    {  57600uL, 12, 1, 0 },
    {  38400uL, 13, 1, 0 },
    {  19200uL, BAUD_19200, 0, 0 },
    {   9600uL, BAUD_9600, 0, 0 }
};
#define ATARI_RATE_COUNT ((u32)(sizeof(k_atari_rates) / sizeof(k_atari_rates[0])))

static wp_bool rate_ok(const atari_transport *at, const atari_rate *r)
{
    if (r->needs_rsvf && (at->fast & (1u << (r->code - 10))) == 0) return WP_FALSE;
    if (r->needs_hard && at->flow != FLOW_HARD) return WP_FALSE;
    return WP_TRUE;
}

/* The rates a port with these fast codes takes, with RTS/CTS on or not;
   the slowest that needs RTS/CTS in *hard_from. */
static void serial_rates_for(unsigned char fast, wp_bool hard, u32 *rates, u32 cap, u32 *n,
                             u32 *hard_from)
{
    atari_transport probe;
    u32 i;

    probe.fast = fast;
    probe.flow = hard ? FLOW_HARD : FLOW_NONE;
    for (i = 0; i < ATARI_RATE_COUNT && *n < cap; i++) {
        if (!rate_ok(&probe, &k_atari_rates[i])) continue;
        rates[(*n)++] = k_atari_rates[i].baud;
        if (k_atari_rates[i].needs_hard && hard_from) *hard_from = k_atari_rates[i].baud;
    }
}

u32 plat_transport_speeds(plat_transport *t, u32 *rates, u32 cap, u32 *current)
{
    atari_transport *at = (atari_transport *)t;
    u32 i, n = 0;

    if (current) *current = 0;
#ifdef RP_ATARI_TCP
    if (t != NULL && *(int *)t == TRANSPORT_TCP) return 0;
#endif
    if (t != NULL && *(int *)t == TRANSPORT_STING) return 0;
    if (at == NULL || at->fd != ATARI_NO_NODE || at->baud == 0) return 0;
    if (current) *current = at->baud;
    for (i = 0; i < ATARI_RATE_COUNT && n < cap; i++)
        if (rate_ok(at, &k_atari_rates[i])) rates[n++] = k_atari_rates[i].baud;
    return n;
}

wp_status plat_transport_set_speed(plat_transport *t, u32 baud)
{
    atari_transport *at = (atari_transport *)t;
    const atari_rate *r = NULL;
    _IOREC *io;
    u32 i, t0;

#ifdef RP_ATARI_TCP
    if (t != NULL && *(int *)t == TRANSPORT_TCP) return WP_UNSUPPORTED;
#endif
    if (t != NULL && *(int *)t == TRANSPORT_STING) return WP_UNSUPPORTED;
    if (at == NULL || at->fd != ATARI_NO_NODE || at->baud == 0) return WP_UNSUPPORTED;
    for (i = 0; i < ATARI_RATE_COUNT; i++)
        if (k_atari_rates[i].baud == baud && rate_ok(at, &k_atari_rates[i])) r = &k_atari_rates[i];
    if (r == NULL) return WP_RANGE;

    /* What is written goes out first, at the old speed: AUX's output
       buffer empties (Iorec's second record), then a character's time
       more for the one in the shifter. */
    io = (_IOREC *)Iorec(0);
    t0 = plat_ticks_ms();
    while (io[1].ibufhd != io[1].ibuftl && !PLAT_TICKS_PASSED(t0, 2000u)) { }
    t0 = plat_ticks_ms();
    while (!PLAT_TICKS_PASSED(t0, 20u)) { }

    Rsconf(r->code, at->flow, (short)RS_INQUIRE, (short)RS_INQUIRE,
           (short)RS_INQUIRE, (short)RS_INQUIRE);
    at->baud = baud;
    return WP_OK;
}

/* ------------------------------------------------------------------ */
/* The four functions platform.h declares: by the endpoint's prefix,     */
/* then by the handle's kind.                                           */
/* ------------------------------------------------------------------ */

wp_status plat_transport_open(const char *endpoint, u32 connect_timeout_ms,
                               plat_transport **out)
{
    if (strncmp(endpoint, "tcp:", 4) == 0) {
        wp_status r = WP_UNSUPPORTED;

        /* MiNTnet when MiNT has a network stack; otherwise STinG. */
#ifdef RP_ATARI_TCP
        r = tcp_open(endpoint + 4, connect_timeout_ms, out);
#endif
#ifndef RP_ATARI_NO_STING
        if (r == WP_UNSUPPORTED)
            r = sting_open(endpoint + 4, connect_timeout_ms, out);
#endif
        return r;
    }
    return serial_open(endpoint, connect_timeout_ms, out);
}

wp_status plat_transport_read(plat_transport *t, u8 *out, u32 out_cap,
                               u32 timeout_ms, u32 *out_len)
{
    if (out_len) *out_len = 0;
#ifdef RP_ATARI_TCP
    if (t != NULL && *(int *)t == TRANSPORT_TCP) {
        if (out_cap == 0) return WP_OK;
        return tcp_read((atari_tcp *)t, out, out_cap, timeout_ms, out_len);
    }
#endif
#ifndef RP_ATARI_NO_STING
    if (t != NULL && *(int *)t == TRANSPORT_STING) {
        if (out_cap == 0) return WP_OK;
        return sting_read((atari_sting *)t, out, out_cap, timeout_ms, out_len);
    }
#endif
    return serial_read(t, out, out_cap, timeout_ms, out_len);
}

wp_status plat_transport_write(plat_transport *t, const u8 *data, u32 len,
                                u32 timeout_ms)
{
#ifdef RP_ATARI_TCP
    if (t != NULL && *(int *)t == TRANSPORT_TCP)
        return tcp_write((atari_tcp *)t, data, len, timeout_ms);
#endif
#ifndef RP_ATARI_NO_STING
    if (t != NULL && *(int *)t == TRANSPORT_STING)
        return sting_write((atari_sting *)t, data, len, timeout_ms);
#endif
    return serial_write(t, data, len, timeout_ms);
}

void plat_transport_close(plat_transport *t)
{
#ifdef RP_ATARI_TCP
    if (t != NULL && *(int *)t == TRANSPORT_TCP) {
        close(((atari_tcp *)t)->fd);
        mem_free(t);
        return;
    }
#endif
#ifndef RP_ATARI_NO_STING
    if (t != NULL && *(int *)t == TRANSPORT_STING) {
        sting_close_cn(((atari_sting *)t)->cn);
        mem_free(t);
        return;
    }
#endif
    serial_close(t);
}

/* Only a build with MiNTnet's code in it, under MiNT. */
wp_bool plat_network_available(void)
{
#ifdef RP_ATARI_TCP
    return have_mint();
#else
    return WP_FALSE;
#endif
}
