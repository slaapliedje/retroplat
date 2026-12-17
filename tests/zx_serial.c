/* SPDX-License-Identifier: LGPL-2.1-or-later */
/* The Spectrum's serial link, checked against a program at the other end
   of the cable (tools/zx/ci_zx_serial.sh): built with RP_ZX_SERIAL and
   one of z88dk's RS-232 libraries.

   At 9600 baud and then each faster rate the port offers (19200 on the
   Interface 1, none on the 128 socket, up to 115200 on the Next) it sends
   "RP?" and its round, expects all 256 byte values back in order, and
   sends them back again for the far end to check. The border shows the
   outcome: blue while it runs, green when every round came back whole,
   red at the first thing that did not (zx_serial_failed names it). */
#include <stdlib.h>
#include "platform.h"
#include "tcell.h"
#include "tcell_zx.h"

/* Where it stopped, for a debugger or a memory dump: the step's name and
   the round. */
const char *zx_serial_failed;
int zx_serial_round;

/* A line of the screen, for the screenshot a gate keeps. */
static void show(int row, const char *s, u32 num)
{
    char digits[11];
    int col = 0, k = 0;
    while (*s && col < 64) tcell_put(row, col++, (u8)*s++, 0x70);
    if (num != 0xFFFFFFFFuL) {
        do { digits[k++] = (char)('0' + num % 10u); num /= 10u; } while (num != 0 && k < 10);
        while (k > 0 && col < 64) tcell_put(row, col++, (u8)digits[--k], 0x70);
    }
    while (col < 64) tcell_put(row, col++, ' ', 0x70);
}

static void stop(void)
{
    volatile u8 spin = 1;
    while (spin) plat_sleep_ms(1000);
}

static void fail(const char *what, int round)
{
    zx_serial_failed = what;
    zx_serial_round = round;
    show(2, "FAILED: ", 0xFFFFFFFFuL);
    show(3, what, (u32)round);
    outp(0xFE, 2);
    stop();
}

static u8 g_buf[256];

static void round_trip(plat_transport *t, int round)
{
    static const char hello[] = "RP?";
    u8 tag = (u8)('0' + round);
    u32 got = 0, n, i;
    wp_status st;

    /* After a change of rate, a moment for the far end to follow. */
    if (round > 1) plat_sleep_ms(300);
    if (plat_transport_write(t, (const u8 *)hello, 3, 5000) != WP_OK) fail("write hello ", round);
    if (plat_transport_write(t, &tag, 1, 5000) != WP_OK) fail("write tag ", round);
    show(1, "Round, bytes in: ", (u32)round * 1000u);
    while (got < 256) {
        st = plat_transport_read(t, g_buf + got, 256 - got, 10000, &n);
        if (st == WP_TIMEOUT) {
            show(4, "bytes in before the timeout: ", got);
            if (got > 0) {
                u32 k, firstbad = 999;
                for (k = 0; k < got; ++k) if (g_buf[k] != (u8)k) { firstbad = k; break; }
                show(5, "first out of order at: ", firstbad);
                show(6, "last byte in: ", g_buf[got - 1]);
            }
            fail("read timeout ", round);
        }
        if (st != WP_OK) fail("read ", round);
        got += n;
    }
    show(1, "Round*1000 + bytes in: ", (u32)round * 1000u + got);
    for (i = 0; i < 256; ++i)
        if (g_buf[i] != (u8)i) fail("byte ", round);
    if (plat_transport_write(t, g_buf, 256, 5000) != WP_OK) fail("echo ", round);
}

int main(void)
{
    plat_transport *t;
    plat_serial_port port;
    u32 rates[8], cur, k, nrates;
    int round = 1;

    outp(0xFE, 1);
    if (!tcell_zx_open()) fail("screen ", 0);
    show(0, "retroplat serial check", 0xFFFFFFFFuL);
    if (plat_serial_ports(&port, 1) != 1) fail("no port ", 0);
    if (plat_transport_open("serial:aux:9600", 2000, &t) != WP_OK) fail("open ", 0);
    nrates = plat_transport_speeds(t, rates, 8, &cur);
    if (cur != 9600uL || nrates == 0) fail("speeds ", 0);
    if (plat_transport_set_speed(t, 12345uL) != WP_RANGE) fail("bad rate ", 0);

    round_trip(t, round++);
    for (k = 0; k < nrates; ++k) {
        if (rates[k] <= 9600uL) break;
        if (plat_transport_set_speed(t, rates[k]) != WP_OK) fail("set speed ", round);
        round_trip(t, round++);
    }
    plat_transport_close(t);
    show(2, "PASSED, rounds: ", (u32)(round - 1));
    outp(0xFE, 4);
    stop();
    return 0;
}
