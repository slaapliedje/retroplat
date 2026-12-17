/* SPDX-License-Identifier: LGPL-2.1-or-later */
/* The QL's serial link, checked against a program at the other end of
   the cable (tools/ql/ci_ql_serial.sh).

   It opens SER1 ("serial:aux:9600") and, at 9600 and then each slower
   rate the port lists, sends "RP?" and its round, expects all 256 byte
   values back in order, and sends them back again for the far end to
   check. ql_serial_result says how it went: "RPQLSERL" (written at run
   time, so no copy of the program file can be mistaken for it), then
   the stage (1 running, 2 every round whole, 3 failed), the round, and
   the step that failed (ql_serial_steps). */
#include <stdlib.h>
#include "platform.h"
#include "tcell.h"
#include "tcell_ql.h"

unsigned char ql_serial_result[12];
char *_endmsg = NULL;

/* Failure steps, for ql_serial_result[10]. */
enum { S_SCREEN = 1, S_PORTS, S_OPEN, S_SPEEDS, S_BADRATE, S_HELLO, S_TAG,
       S_TIMEOUT, S_READ, S_BYTE, S_ECHO, S_SETSPEED };

static void show(int row, const char *s, u32 num)
{
    char digits[11];
    int col = 0, k = 0;

    while (*s && col < QL_COLS) tcell_put(row, col++, (u8)*s++, 0x70);
    if (num != 0xFFFFFFFFuL) {
        do { digits[k++] = (char)('0' + num % 10u); num /= 10u; } while (num != 0 && k < 10);
        while (k > 0 && col < QL_COLS) tcell_put(row, col++, (u8)digits[--k], 0x70);
    }
    while (col < QL_COLS) tcell_put(row, col++, ' ', 0x70);
}

static void finish(void)
{
    u8 a, s;
    tcell_key(&a, &s);                  /* until a key, so the screen can be seen */
    tcell_ql_close();
    exit(0);
}

static void fail(int step, int round)
{
    ql_serial_result[9] = (unsigned char)round;
    ql_serial_result[10] = (unsigned char)step;
    ql_serial_result[8] = 3;
    show(2, "FAILED at step, round*100: ", (u32)step + (u32)round * 100u);
    finish();
}

static u8 g_buf[256];

static void round_trip(plat_transport *t, int round)
{
    static const char hello[] = "RP?";
    u8 tag = (u8)('0' + round);
    u32 got = 0, n, i;
    wp_status st;

    ql_serial_result[9] = (unsigned char)round;
    if (round > 1) plat_sleep_ms(300);  /* a moment for the far end to follow */
    if (plat_transport_write(t, (const u8 *)hello, 3, 5000) != WP_OK) fail(S_HELLO, round);
    if (plat_transport_write(t, &tag, 1, 5000) != WP_OK) fail(S_TAG, round);
    while (got < 256) {
        st = plat_transport_read(t, g_buf + got, 256 - got, 10000, &n);
        if (st == WP_TIMEOUT) { show(3, "bytes in before the timeout: ", got); fail(S_TIMEOUT, round); }
        if (st != WP_OK) fail(S_READ, round);
        got += n;
    }
    show(1, "Round*1000 + bytes in: ", (u32)round * 1000u + got);
    for (i = 0; i < 256; ++i)
        if (g_buf[i] != (u8)i) fail(S_BYTE, round);
    if (plat_transport_write(t, g_buf, 256, 5000) != WP_OK) fail(S_ECHO, round);
}

int main(void)
{
    static const char sig[8] = { 'Q', 'O', 'P', 'K', 'R', 'D', 'Q', 'K' };   /* one less */
    plat_transport *t;
    plat_serial_port ports[2];
    u32 rates[8], cur, k, nrates;
    int i, round = 1;

    for (i = 0; i < 8; i++) ql_serial_result[i] = (unsigned char)(sig[i] + 1);
    ql_serial_result[8] = 1;
    if (!tcell_ql_open()) { ql_serial_result[10] = S_SCREEN; ql_serial_result[8] = 3; return 1; }
    show(0, "retroplat serial check on the QL", 0xFFFFFFFFuL);
    if (plat_serial_ports(ports, 2) != 2) fail(S_PORTS, 0);
    if (plat_transport_open("serial:aux:9600", 2000, &t) != WP_OK) fail(S_OPEN, 0);
    nrates = plat_transport_speeds(t, rates, 8, &cur);
    if (cur != 9600uL || nrates == 0) fail(S_SPEEDS, 0);
    if (plat_transport_set_speed(t, 12345uL) != WP_RANGE) fail(S_BADRATE, 0);

    round_trip(t, round++);
    for (k = 0; k < nrates; ++k) {
        if (rates[k] >= 9600uL) continue;
        if (plat_transport_set_speed(t, rates[k]) != WP_OK) fail(S_SETSPEED, round);
        round_trip(t, round++);
    }
    plat_transport_close(t);
    show(2, "PASSED, rounds: ", (u32)(round - 1));
    ql_serial_result[8] = 2;
    finish();
    return 0;
}
