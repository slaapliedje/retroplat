/* SPDX-License-Identifier: LGPL-2.1-or-later */
#include <stddef.h>
#include <stdlib.h>
#include <string.h>
#include "platform.h"
#include "tcell_zx.h"

/* The byte link: one serial port, whose code a program chooses when it
   links, because z88dk gives the two under the same names:

     -DRP_ZX_SERIAL=1 ... -lrs232if1    the Interface 1's RS-232 socket
     -DRP_ZX_SERIAL=2 ... -lrs232plus   the 128K/+2/+2A/+3's RS232/MIDI
                                        socket (the AY's I/O port)
     -DRP_ZX_SERIAL=3                   the Spectrum Next's UART (no
                                        library; see "The Next's UART")

   Built without RP_ZX_SERIAL the backend lists no port and opens
   nothing, as on a machine without one. The endpoint is
   "serial:aux:<baud>[:<flow>]" ("if1" or "rs232" are taken for "aux");
   <flow> is accepted and changes nothing, since both ports always
   handshake (see below).

   Both are bit-banged by the Z80 with interrupts off, so a byte can be
   taken only while the program is waiting for one. The Spectrum says
   when it is waiting -- CTS on the Interface 1, the AY's CTS line on the
   128 -- and the other end must send only then: RTS/CTS on the far end
   is not optional. One more byte that started before the line dropped is
   caught and kept, as the ROMs do. A frame clock that stops while the
   Z80's interrupts are off would stop the timeouts too, so after each
   byte routine they are turned back on.

   Writing waits, up to the timeout, for the other end to say it is
   ready (DTR on the Interface 1) before each byte, so a cable with
   nothing on the end times out rather than hanging, as the ROM's own
   routine would. */

#ifndef RP_ZX_SERIAL

wp_status plat_transport_open(const char *endpoint, u32 connect_timeout_ms,
                               plat_transport **out)
{
    WP_UNUSED(endpoint); WP_UNUSED(connect_timeout_ms);
    if (out != NULL) *out = NULL;
    return WP_ERR;
}

wp_status plat_transport_read(plat_transport *t, u8 *out, u32 out_cap,
                               u32 timeout_ms, u32 *out_len)
{
    WP_UNUSED(t); WP_UNUSED(out); WP_UNUSED(out_cap); WP_UNUSED(timeout_ms);
    if (out_len != NULL) *out_len = 0;
    return WP_ERR;
}

wp_status plat_transport_write(plat_transport *t, const u8 *data, u32 len,
                                u32 timeout_ms)
{
    WP_UNUSED(t); WP_UNUSED(data); WP_UNUSED(len); WP_UNUSED(timeout_ms);
    return WP_ERR;
}

void plat_transport_close(plat_transport *t)
{
    WP_UNUSED(t);
}

u32 plat_transport_speeds(plat_transport *t, u32 *rates, u32 cap, u32 *current)
{
    WP_UNUSED(t); WP_UNUSED(rates); WP_UNUSED(cap);
    if (current != NULL) *current = 0;
    return 0;
}

wp_status plat_transport_set_speed(plat_transport *t, u32 baud)
{
    WP_UNUSED(t); WP_UNUSED(baud);
    return WP_ERR;
}

u32 plat_serial_ports(plat_serial_port *out, u32 cap)
{
    WP_UNUSED(out); WP_UNUSED(cap);
    return 0;
}

u32 plat_serial_port_speeds(const char *name, u32 *rates, u32 cap, u32 *hard_from)
{
    WP_UNUSED(name); WP_UNUSED(rates); WP_UNUSED(cap);
    if (hard_from != NULL) *hard_from = 0;
    return 0;
}

#elif RP_ZX_SERIAL == 3

/* -- The Next's UART --------------------------------------------------

   The Next's own UART, not bit-banged: a receive buffer the hardware
   fills, so bytes arrive whether or not the program is waiting, and the
   far end needs no handshake. Ports (the Next's "UART" registers):

     0x133B  read: status -- bit 0 bytes waiting, bit 1 transmit buffer
             full, bit 2 receive overflow (clears on read), bit 4
             transmit buffer empty; write: send a byte
     0x143B  read: the next byte; write: the prescaler's low 14 bits,
             seven at a time (bit 7 clear: bits 0-6; set: bits 7-13)
     0x153B  write: bit 6 picks the Pi's UART rather than the ESP's;
             bit 4 set writes bits 0-2 as the prescaler's bits 14-16

   The prescaler is the system clock over the rate, and the clock is
   whichever NextReg 0x11 (video timing) names. This uses the ESP's UART,
   the one on the Wi-Fi header, which is the one the MiSTer's Next core
   wires to the MiSTer's own serial line. */

static const u32 g_rates[] = { 115200uL, 57600uL, 38400uL, 19200uL, 9600uL,
                               4800uL, 2400uL, 1200uL };
#define N_RATES (sizeof(g_rates) / sizeof(g_rates[0]))
#define PORT_LABEL "Next UART"

#define UART_STATUS 0x133Bu
#define UART_TX     0x133Bu
#define UART_RX     0x143Bu
#define UART_CTRL   0x153Bu
#define ST_RX_READY 0x01
#define ST_TX_FULL  0x02
#define ST_TX_EMPTY 0x10

/* NextReg 0x11's timings, as the clock each runs the machine at. */
static const u32 g_clk28[8] = {
    28000000uL, 28571429uL, 29464286uL, 30000000uL,
    31000000uL, 32000000uL, 33000000uL, 27000000uL
};

static wp_bool g_open;
static u32 g_baud;

static u32 frames_for(u32 ms)
{
    return ms / 20u + 1u;
}

static int eq_nocase(const char *a, const char *b, size_t n)
{
    size_t i;
    for (i = 0; i < n; ++i) {
        char x = a[i], y = b[i];
        if (x >= 'A' && x <= 'Z') x = (char)(x - 'A' + 'a');
        if (y >= 'A' && y <= 'Z') y = (char)(y - 'A' + 'a');
        if (x != y) return 0;
        if (x == '\0') return 1;
    }
    return 1;
}

static wp_bool listed(u32 baud)
{
    u32 i;
    for (i = 0; i < N_RATES; ++i)
        if (g_rates[i] == baud) return WP_TRUE;
    return WP_FALSE;
}

static u8 status(void)
{
    return (u8)inp(UART_STATUS);
}

static wp_status set_rate(u32 baud)
{
    u32 p, since;
    u8 timing;

    if (!listed(baud)) return WP_RANGE;
    /* What has been written goes out at the old rate first. */
    since = zx_frames();
    while (!(status() & ST_TX_EMPTY))
        if ((u32)(zx_frames() - since) > 50u) break;
    outp(0x243Bu, 0x11);
    timing = (u8)(inp(0x253Bu) & 0x07);
    p = (g_clk28[timing] + baud / 2u) / baud;
    outp(UART_CTRL, (u8)(0x10 | ((p >> 14) & 0x07)));      /* the ESP's UART */
    outp(UART_RX, (u8)(p & 0x7F));
    outp(UART_RX, (u8)(0x80 | ((p >> 7) & 0x7F)));
    g_baud = baud;
    return WP_OK;
}

wp_status plat_transport_open(const char *endpoint, u32 connect_timeout_ms,
                               plat_transport **out)
{
    const char *dev, *p;
    size_t dlen;
    u32 baud = 0;
    u16 n;
    WP_UNUSED(connect_timeout_ms);
    if (out != NULL) *out = NULL;
    if (endpoint == NULL || out == NULL) return WP_ERR;
    if (strncmp(endpoint, "serial:", 7) != 0) return WP_UNSUPPORTED;
    if (g_open) return WP_ERR;
    dev = endpoint + 7;
    p = strchr(dev, ':');
    dlen = p != NULL ? (size_t)(p - dev) : strlen(dev);
    if (!((dlen == 3 && (eq_nocase(dev, "aux", 3) || eq_nocase(dev, "esp", 3)))))
        return WP_ERR;
    if (p != NULL) {
        ++p;
        while (*p >= '0' && *p <= '9') baud = baud * 10u + (u32)(*p++ - '0');
        if (*p != '\0' && *p != ':') return WP_ERR;
        if (*p == ':' && !(eq_nocase(p + 1, "none", 5) || eq_nocase(p + 1, "hard", 5)))
            return WP_ERR;
    }
    if (baud == 0) baud = 9600uL;
    if (set_rate(baud) != WP_OK) return WP_ERR;
    /* Whatever was waiting from before is not ours. */
    for (n = 0; n < 2048u && (status() & ST_RX_READY); ++n) (void)inp(UART_RX);
    g_open = WP_TRUE;
    *out = (plat_transport *)&g_open;
    return WP_OK;
}

wp_status plat_transport_read(plat_transport *t, u8 *out, u32 out_cap,
                               u32 timeout_ms, u32 *out_len)
{
    u32 n = 0, start, wait;
    if (out_len != NULL) *out_len = 0;
    if (t == NULL || !g_open || out_len == NULL) return WP_ERR;
    if (out_cap == 0) return WP_OK;
    start = zx_frames();
    wait = frames_for(timeout_ms);
    while (!(status() & ST_RX_READY))
        if ((u32)(zx_frames() - start) >= wait) return WP_TIMEOUT;
    while (n < out_cap && (status() & ST_RX_READY)) out[n++] = (u8)inp(UART_RX);
    *out_len = n;
    return WP_OK;
}

wp_status plat_transport_write(plat_transport *t, const u8 *data, u32 len,
                                u32 timeout_ms)
{
    u32 i, since, wait;
    if (t == NULL || !g_open) return WP_ERR;
    wait = frames_for(timeout_ms);
    for (i = 0; i < len; ++i) {
        since = zx_frames();
        while (status() & ST_TX_FULL)
            if ((u32)(zx_frames() - since) >= wait) return WP_TIMEOUT;
        outp(UART_TX, data[i]);
    }
    return WP_OK;
}

void plat_transport_close(plat_transport *t)
{
    u32 since;
    if (t == NULL || !g_open) return;
    since = zx_frames();
    while (!(status() & ST_TX_EMPTY))
        if ((u32)(zx_frames() - since) > 50u) break;
    g_open = WP_FALSE;
}

u32 plat_transport_speeds(plat_transport *t, u32 *rates, u32 cap, u32 *current)
{
    u32 i;
    if (t == NULL || !g_open) {
        if (current != NULL) *current = 0;
        return 0;
    }
    if (current != NULL) *current = g_baud;
    for (i = 0; i < N_RATES && i < cap; ++i) rates[i] = g_rates[i];
    return i;
}

wp_status plat_transport_set_speed(plat_transport *t, u32 baud)
{
    if (t == NULL || !g_open) return WP_ERR;
    return set_rate(baud);
}

u32 plat_serial_ports(plat_serial_port *out, u32 cap)
{
    if (out == NULL || cap == 0) return 1;
    strcpy(out[0].name, "aux");
    strcpy(out[0].label, PORT_LABEL);
    out[0].flags = PLAT_PORT_CURRENT;
    return 1;
}

u32 plat_serial_port_speeds(const char *name, u32 *rates, u32 cap, u32 *hard_from)
{
    u32 i;
    if (hard_from != NULL) *hard_from = 0;
    if (name == NULL || !(eq_nocase(name, "aux", 4) || eq_nocase(name, "esp", 4)))
        return 0;
    for (i = 0; i < N_RATES && i < cap; ++i) rates[i] = g_rates[i];
    return i;
}

#else /* RP_ZX_SERIAL 1 or 2 */

#include <rs232.h>

/* The rates each port takes reliably, fastest first. The Interface 1's
   routine is timed to 38400 on paper, but its receive loop samples the
   line too coarsely to be trusted past 19200; z88dk's 128 routine stops
   at 9600. */
#if RP_ZX_SERIAL == 1
static const u32 g_rates[] = { 19200uL, 9600uL, 4800uL, 2400uL, 1200uL, 300uL };
#define PORT_LABEL "Interface 1 RS-232"
#else
static const u32 g_rates[] = { 9600uL, 4800uL, 2400uL, 1200uL, 300uL };
#define PORT_LABEL "RS232/MIDI"
#endif
#define N_RATES (sizeof(g_rates) / sizeof(g_rates[0]))

static wp_bool g_open;
static u32 g_baud;

static u8 rate_code(u32 baud)
{
    switch (baud) {
    case 300uL:   return RS_BAUD_300;
    case 1200uL:  return RS_BAUD_1200;
    case 2400uL:  return RS_BAUD_2400;
    case 4800uL:  return RS_BAUD_4800;
    case 9600uL:  return RS_BAUD_9600;
    case 19200uL: return RS_BAUD_19200;
    default:      return 0xFF;
    }
}

static wp_bool listed(u32 baud)
{
    u32 i;
    for (i = 0; i < N_RATES; ++i)
        if (g_rates[i] == baud) return WP_TRUE;
    return WP_FALSE;
}

static void interrupts_on(void)
{
#asm
    ei
#endasm
}

/* 1 when the far end says it will take a byte. */
static int peer_ready(void)
{
#if RP_ZX_SERIAL == 1
    return (inp(0xEF) & 0x08) != 0;      /* the Interface 1's DTR */
#else
    return 1;                            /* the 128 routine waits itself, briefly */
#endif
}

static u32 frames_for(u32 ms)
{
    return ms / 20u + 1u;
}

/* The frame clock is the ROM's, which counts only the interrupts the Z80
   takes; a byte routine that is waiting for a start bit has them off for
   most of a frame, and the interrupt is asserted for only 32 T-states, so
   while reading the clock hardly moves. Each wait that ends with no byte
   is also at least this long, by the routine's own count -- the
   Interface 1's 800 passes of its sampling loop are about 23 ms at
   3.5 MHz, the 128's 250 passes about 4 ms -- and the timeout goes by
   whichever of the two has gone further. Both figures are rounded down,
   so a timeout can run long but never short. */
#if RP_ZX_SERIAL == 1
#define MISS_MS 20u
#else
#define MISS_MS 3u
#endif

/* Compares a and b, ignoring case, for at most n characters or to the
   end of both. */
static int eq_nocase(const char *a, const char *b, size_t n)
{
    size_t i;
    for (i = 0; i < n; ++i) {
        char x = a[i], y = b[i];
        if (x >= 'A' && x <= 'Z') x = (char)(x - 'A' + 'a');
        if (y >= 'A' && y <= 'Z') y = (char)(y - 'A' + 'a');
        if (x != y) return 0;
        if (x == '\0') return 1;
    }
    return 1;
}

static wp_status set_rate(u32 baud)
{
    u8 code = rate_code(baud);
    if (code == 0xFF || !listed(baud)) return WP_RANGE;
    if (rs232_params((u8)(code | RS_STOP_1 | RS_BITS_8), RS_PAR_NONE) != RS_ERR_OK) {
        interrupts_on();
        return WP_ERR;
    }
    interrupts_on();
    g_baud = baud;
    return WP_OK;
}

wp_status plat_transport_open(const char *endpoint, u32 connect_timeout_ms,
                               plat_transport **out)
{
    const char *dev, *p;
    size_t dlen;
    u32 baud = 0;
    WP_UNUSED(connect_timeout_ms);
    if (out != NULL) *out = NULL;
    if (endpoint == NULL || out == NULL) return WP_ERR;
    if (strncmp(endpoint, "serial:", 7) != 0) return WP_UNSUPPORTED;
    if (g_open) return WP_ERR;

    dev = endpoint + 7;
    p = strchr(dev, ':');
    dlen = p != NULL ? (size_t)(p - dev) : strlen(dev);
    if (!((dlen == 3 && (eq_nocase(dev, "aux", 3) || eq_nocase(dev, "if1", 3)))
          || (dlen == 5 && eq_nocase(dev, "rs232", 5))))
        return WP_ERR;
    if (p != NULL) {
        ++p;
        while (*p >= '0' && *p <= '9') baud = baud * 10u + (u32)(*p++ - '0');
        if (*p != '\0' && *p != ':') return WP_ERR;
        if (*p == ':' && !(eq_nocase(p + 1, "none", 5) || eq_nocase(p + 1, "hard", 5)))
            return WP_ERR;
    }
    if (baud == 0) baud = 9600uL;
    if (!listed(baud)) return WP_ERR;

    if (rs232_init() != RS_ERR_OK) { interrupts_on(); return WP_ERR; }
    interrupts_on();
    if (set_rate(baud) != WP_OK) return WP_ERR;
    g_open = WP_TRUE;
    *out = (plat_transport *)&g_open;
    return WP_OK;
}

wp_status plat_transport_read(plat_transport *t, u8 *out, u32 out_cap,
                               u32 timeout_ms, u32 *out_len)
{
    u32 n = 0, start, wait, missed_ms = 0;
    u8 c;
    if (out_len != NULL) *out_len = 0;
    if (t == NULL || !g_open || out_len == NULL) return WP_ERR;
    if (out_cap == 0) return WP_OK;
    start = zx_frames();
    wait = frames_for(timeout_ms);
    for (;;) {
        u8 r = rs232_get(&c);
        interrupts_on();
        if (r == RS_ERR_OK) {
            out[n++] = c;
            if (n == out_cap) break;
            continue;                    /* take what follows straight away */
        }
        if (n > 0) break;                /* the far end has paused: give what came */
        missed_ms += MISS_MS;
        if (missed_ms >= timeout_ms || (u32)(zx_frames() - start) >= wait)
            return WP_TIMEOUT;
    }
    *out_len = n;
    return WP_OK;
}

wp_status plat_transport_write(plat_transport *t, const u8 *data, u32 len,
                                u32 timeout_ms)
{
    u32 i, since, wait;
    if (t == NULL || !g_open) return WP_ERR;
    wait = frames_for(timeout_ms);
    for (i = 0; i < len; ++i) {
        since = zx_frames();
        while (!peer_ready())
            if ((u32)(zx_frames() - since) >= wait) return WP_TIMEOUT;
        (void)rs232_put(data[i]);
        interrupts_on();
    }
    return WP_OK;
}

void plat_transport_close(plat_transport *t)
{
    if (t == NULL || !g_open) return;
    (void)rs232_close();
    interrupts_on();
    g_open = WP_FALSE;
}

u32 plat_transport_speeds(plat_transport *t, u32 *rates, u32 cap, u32 *current)
{
    u32 i;
    if (t == NULL || !g_open) {
        if (current != NULL) *current = 0;
        return 0;
    }
    if (current != NULL) *current = g_baud;
    for (i = 0; i < N_RATES && i < cap; ++i) rates[i] = g_rates[i];
    return i;
}

wp_status plat_transport_set_speed(plat_transport *t, u32 baud)
{
    if (t == NULL || !g_open) return WP_ERR;
    return set_rate(baud);
}

u32 plat_serial_ports(plat_serial_port *out, u32 cap)
{
    if (out == NULL || cap == 0) return 1;
    strcpy(out[0].name, "aux");
    strcpy(out[0].label, PORT_LABEL);
    out[0].flags = PLAT_PORT_CURRENT;
    return 1;
}

u32 plat_serial_port_speeds(const char *name, u32 *rates, u32 cap, u32 *hard_from)
{
    u32 i;
    if (hard_from != NULL) *hard_from = 0;
    if (name == NULL || !(eq_nocase(name, "aux", 4) || eq_nocase(name, "if1", 4)
                          || eq_nocase(name, "rs232", 6)))
        return 0;
    for (i = 0; i < N_RATES && i < cap; ++i) rates[i] = g_rates[i];
    return i;
}

#endif /* RP_ZX_SERIAL */

wp_bool plat_network_available(void)
{
    return WP_FALSE;
}
