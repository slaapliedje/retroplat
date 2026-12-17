/* SPDX-License-Identifier: LGPL-2.1-or-later */
/* The Spectrum Next's tcp: transport (backends/zx/transport_zx.c, built
   with RP_ZX_SERIAL=3), compiled on the host against a pretend UART with
   a pretend ESP8266 on the far end: the AT dialogue as the ESP8266's AT
   command set gives it, a TCP connection that echoes what it is sent, and
   the cases a real module and network can produce -- no module, a refused
   connection, data arriving in the middle of a send, the far end closing.
   make check-zx-esp runs it. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* The machine under the transport. */
static unsigned long g_ticks;
static int mock_inp(unsigned port);
static void mock_outp(unsigned port, unsigned val);
#define inp(p) mock_inp(p)
#define outp(p, v) mock_outp((p), (unsigned)(v))
#define RP_ZX_SERIAL 3
#include "../backends/zx/transport_zx.c"

u32 zx_frames(void) { return (u32)g_ticks++; }   /* time passes as it is asked */

/* -- The pretend module -- */

static unsigned char g_out[65536];        /* module -> Spectrum */
static unsigned g_out_head, g_out_tail;
static unsigned char g_echo[65536];       /* the far end's echo, not sent yet */
static unsigned g_echo_len;
static char g_cmd[128];
static unsigned g_cmd_len;
static int g_alive = 1, g_echo_on = 1, g_connected = 0;
static unsigned g_data_left;               /* AT+CIPSEND bytes still to come */
static unsigned g_data_total;
static int g_inject;                       /* bytes of echo to slip in before SEND OK */
static char g_target[80];

static void emit(const char *s)
{
    while (*s) g_out[(g_out_head++) & 0xFFFF] = (unsigned char)*s++;
}

static void emit_bytes(const unsigned char *b, unsigned n)
{
    while (n--) g_out[(g_out_head++) & 0xFFFF] = *b++;
}

static void ipd(unsigned n)
{
    char head[24];
    if (n > g_echo_len) n = g_echo_len;
    if (n == 0) return;
    sprintf(head, "\r\n+IPD,%u:", n);
    emit(head);
    emit_bytes(g_echo, n);
    memmove(g_echo, g_echo + n, g_echo_len - n);
    g_echo_len -= n;
}

/* The far end sends what it has echoed, in packets as a network would. */
static void release_echo(void)
{
    while (g_echo_len != 0) ipd(g_echo_len > 200u ? 200u : g_echo_len);
}

static void esp_command(void)
{
    if (strcmp(g_cmd, "AT") == 0) emit("\r\nOK\r\n");
    else if (strcmp(g_cmd, "ATE0") == 0) { g_echo_on = 0; emit("\r\nOK\r\n"); }
    else if (strcmp(g_cmd, "AT+CIPMUX=0") == 0) emit("\r\nOK\r\n");
    else if (strcmp(g_cmd, "AT+CIPCLOSE") == 0) {
        if (g_connected) { g_connected = 0; emit("CLOSED\r\n\r\nOK\r\n"); }
        else emit("\r\nERROR\r\n");
    } else if (strncmp(g_cmd, "AT+CIPSTART=", 12) == 0) {
        strcpy(g_target, g_cmd + 12);
        if (strcmp(g_target, "\"TCP\",\"gw.example\",5150") == 0) {
            g_connected = 1;
            emit("CONNECT\r\n\r\nOK\r\n");
        } else {
            emit("\r\nERROR\r\nCLOSED\r\n");
        }
    } else if (strncmp(g_cmd, "AT+CIPSEND=", 11) == 0) {
        if (!g_connected) { emit("\r\nERROR\r\n"); return; }
        g_data_left = g_data_total = (unsigned)atoi(g_cmd + 11);
        emit("\r\nOK\r\n> ");
    } else {
        emit("\r\nERROR\r\n");
    }
}

static void module_takes(unsigned char b)
{
    if (!g_alive) return;
    if (g_data_left != 0) {
        char line[32];
        g_echo[g_echo_len++] = b;
        if (--g_data_left == 0) {
            sprintf(line, "\r\nRecv %u bytes\r\n", g_data_total);
            emit(line);
            if (g_inject) { ipd((unsigned)g_inject); g_inject = 0; }
            emit("\r\nSEND OK\r\n");
        }
        return;
    }
    if (g_echo_on) emit_bytes(&b, 1);
    if (b == '\n') {
        if (g_cmd_len && g_cmd[g_cmd_len - 1] == '\r') g_cmd_len--;
        g_cmd[g_cmd_len] = '\0';
        g_cmd_len = 0;
        esp_command();
    } else if (g_cmd_len < sizeof(g_cmd) - 1) {
        g_cmd[g_cmd_len++] = (char)b;
    }
}

static int mock_inp(unsigned port)
{
    if (port == UART_STATUS) {
        int st = ST_TX_EMPTY;
        if (g_out_tail != g_out_head) st |= ST_RX_READY;
        return st;
    }
    if (port == UART_RX) {
        if (g_out_tail == g_out_head) return 0;
        return g_out[(g_out_tail++) & 0xFFFF];
    }
    return 0;                                   /* NextReg 0x11: timing 0 */
}

static void mock_outp(unsigned port, unsigned val)
{
    if (port == UART_TX) module_takes((unsigned char)val);
}

/* -- The checks -- */

static int g_fail;
#define CHECK(c, what) do { if (!(c)) { printf("zx_esp_host: FAIL: %s\n", what); g_fail++; } } while (0)

static void reset_module(int alive)
{
    g_out_head = g_out_tail = 0; g_echo_len = 0; g_cmd_len = 0;
    g_alive = alive; g_echo_on = 1; g_connected = 0; g_data_left = 0; g_inject = 0;
}

static int read_all(plat_transport *t, unsigned char *buf, unsigned want)
{
    unsigned got = 0;
    u32 n;
    while (got < want) {
        wp_status st = plat_transport_read(t, buf + got, want - got, 1000, &n);
        if (st != WP_OK) return (int)got;
        got += (unsigned)n;
    }
    return (int)got;
}

int main(void)
{
    static unsigned char msg[1500], back[1500];
    plat_transport *t;
    u32 rates[4], cur, n;
    unsigned i;

    for (i = 0; i < sizeof(msg); ++i) msg[i] = (unsigned char)(i * 7 + 3);

    /* The same UART as a plain serial port: bytes straight through. */
    reset_module(0);
    CHECK(plat_transport_open("serial:aux:57600", 2000, &t) == WP_OK, "serial open");
    CHECK(plat_transport_speeds(t, rates, 4, &cur) == 4 && cur == 57600uL, "serial speeds");
    {
        plat_transport *t2;
        CHECK(plat_transport_open("tcp:gw.example:5150", 2000, &t2) == WP_ERR, "one link at a time");
    }
    emit("RP?1");
    CHECK(read_all(t, back, 4) == 4 && memcmp(back, "RP?1", 4) == 0, "serial read");
    CHECK(plat_transport_set_speed(t, 12345) == WP_RANGE, "serial: a rate it does not take");
    plat_transport_close(t);

    reset_module(0);
    CHECK(plat_transport_open("tcp:gw.example:5150", 2000, &t) == WP_ERR, "no module: open fails");

    reset_module(1);
    CHECK(plat_transport_open("tcp:elsewhere:23", 2000, &t) == WP_ERR, "refused: open fails");
    CHECK(plat_transport_open("tcp:noport", 2000, &t) == WP_ERR, "no port: open fails");

    reset_module(1);
    CHECK(plat_transport_open("tcp:gw.example:5150", 2000, &t) == WP_OK, "open");
    CHECK(strcmp(g_target, "\"TCP\",\"gw.example\",5150") == 0, "AT+CIPSTART names the host and port");
    CHECK(plat_transport_speeds(t, rates, 4, &cur) == 0, "a TCP link has no speeds");
    CHECK(plat_transport_set_speed(t, 9600) == WP_UNSUPPORTED, "nor sets one");

    /* A short message and its echo. */
    CHECK(plat_transport_write(t, msg, 300, 2000) == WP_OK, "write 300");
    release_echo();
    CHECK(read_all(t, back, 300) == 300 && memcmp(back, msg, 300) == 0, "300 bytes echoed whole");

    /* Data arriving in the middle of a send, and a message past one
       AT+CIPSEND (1024 bytes): its first part's echo comes back between
       the two sends, the rest after. */
    g_inject = 100;
    CHECK(plat_transport_write(t, msg, 40, 2000) == WP_OK, "write 40 (echo slipped into the send)");
    CHECK(plat_transport_write(t, msg + 40, 360, 2000) == WP_OK, "write 360");
    release_echo();
    CHECK(read_all(t, back, 400) == 400 && memcmp(back, msg, 400) == 0, "400 bytes back, in order");
    CHECK(plat_transport_write(t, msg, 1300, 4000) == WP_OK, "write 1300 (two AT+CIPSENDs)");
    for (i = 0; i < 1300; i += n) {
        release_echo();
        if (plat_transport_read(t, back + i, 1300 - i, 1000, &n) != WP_OK) break;
    }
    CHECK(i == 1300 && memcmp(back, msg, 1300) == 0, "1300 bytes back whole");

    /* Nothing to read: a timeout, not an error. */
    CHECK(plat_transport_read(t, back, 10, 200, &n) == WP_TIMEOUT, "an idle line times out");

    /* The far end closes: what it sent first is still read, then an error. */
    memcpy(g_echo, "bye", 3); g_echo_len = 3;
    release_echo();
    emit("CLOSED\r\n");
    g_connected = 0;
    CHECK(read_all(t, back, 3) == 3 && memcmp(back, "bye", 3) == 0, "the last bytes before CLOSED");
    CHECK(plat_transport_read(t, back, 10, 200, &n) == WP_ERR, "then the closed link says so");
    CHECK(plat_transport_write(t, msg, 10, 1000) == WP_ERR, "and a write to it fails");
    plat_transport_close(t);

    /* Open again after a close. */
    reset_module(1);
    g_echo_on = 0;
    CHECK(plat_transport_open("tcp:gw.example:5150", 2000, &t) == WP_OK, "open again");
    plat_transport_close(t);
    CHECK(!g_connected, "close sends AT+CIPCLOSE");
    CHECK(plat_network_available(), "the Next says it has a network");

    if (g_fail) return 1;
    printf("zx_esp_host: the Next's tcp: link passed against a pretend ESP8266\n");
    return 0;
}
