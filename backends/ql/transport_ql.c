/* SPDX-License-Identifier: LGPL-2.1-or-later */
#include <stddef.h>
#include <string.h>
#include <qdos.h>
#include "platform.h"
#include "tcell_ql.h"

/* The QL's two serial ports, SER1 and SER2, through QDOS's own serial
   channels: "serial:ser1:9600" (or "aux", which is SER1), with ":hard"
   for the port's handshake lines (QDOS's "h") or ":none" to ignore them
   ("i", the default). The channel is opened raw ("r"): no end-of-file
   character and no line-end conversion, so all 256 byte values pass.

   QDOS sets one rate for both ports (BAUD, mt_baud), so changing it on
   one changes the other. The rates listed are those a stock QL receives
   reliably: its keyboard processor (the 8049) takes serial input, and
   loses bytes above 9600; a QL with the Hermes replacement does 19200,
   which is not detected here. There is no TCP. */

static const u32 g_rates[] = { 9600uL, 4800uL, 2400uL, 1200uL };
#define N_RATES (sizeof(g_rates) / sizeof(g_rates[0]))

typedef struct {
    chanid_t ch;
    u32 baud;
    u32 drain_until;            /* ticks (ms) when what was written has gone */
} ql_link;

static ql_link g_link[2] = { { -1, 0, 0 }, { -1, 0, 0 } };

static u32 now_ms(void)
{
    return ql_frames() * 20uL;
}

/* A timeout in QDOS frames (50 a second), at most what timeout_t holds. */
static timeout_t frames(u32 ms)
{
    u32 f = (ms + 19uL) / 20uL;

    return (timeout_t)(f > 32000uL ? 32000 : f);
}

static int eq_nocase(const char *a, const char *b, size_t n)
{
    size_t i;

    for (i = 0; i < n; i++) {
        char x = a[i], y = b[i];
        if (x >= 'A' && x <= 'Z') x = (char)(x + 32);
        if (y >= 'A' && y <= 'Z') y = (char)(y + 32);
        if (x != y) return 0;
        if (x == '\0') return 1;
    }
    return 1;
}

/* 0 for SER1, 1 for SER2, -1 for neither. */
static int port_of(const char *name, size_t len)
{
    if ((len == 3 && eq_nocase(name, "aux", 3)) || (len == 4 && eq_nocase(name, "ser1", 4))) return 0;
    if (len == 4 && eq_nocase(name, "ser2", 4)) return 1;
    return -1;
}

static wp_bool rate_listed(u32 baud)
{
    u32 i;

    for (i = 0; i < N_RATES; i++) if (g_rates[i] == baud) return WP_TRUE;
    return WP_FALSE;
}

wp_status plat_transport_open(const char *endpoint, u32 connect_timeout_ms,
                               plat_transport **out)
{
    const char *dev, *p;
    size_t dlen;
    u32 baud = 0;
    int port;
    wp_bool hard = WP_FALSE;
    char name[8];

    WP_UNUSED(connect_timeout_ms);
    if (out != NULL) *out = NULL;
    if (endpoint == NULL || out == NULL) return WP_ERR;
    if (strncmp(endpoint, "serial:", 7) != 0) return WP_UNSUPPORTED;
    dev = endpoint + 7;
    p = strchr(dev, ':');
    dlen = p != NULL ? (size_t)(p - dev) : strlen(dev);
    port = port_of(dev, dlen);
    if (port < 0 || g_link[port].ch >= 0) return WP_ERR;
    if (p != NULL) {
        ++p;
        while (*p >= '0' && *p <= '9') baud = baud * 10u + (u32)(*p++ - '0');
        if (*p == ':') {
            if (eq_nocase(p + 1, "hard", 5)) hard = WP_TRUE;
            else if (!eq_nocase(p + 1, "none", 5)) return WP_ERR;
        } else if (*p != '\0') {
            return WP_ERR;
        }
    }
    if (baud == 0) baud = 9600uL;
    if (!rate_listed(baud)) return WP_ERR;
    mt_baud((long)baud);
    strcpy(name, port == 0 ? "ser1" : "ser2");
    strcat(name, hard ? "hr" : "ir");
    g_link[port].ch = io_open(name, 0);
    if (g_link[port].ch < 0) { g_link[port].ch = -1; return WP_ERR; }
    g_link[port].baud = baud;
    g_link[port].drain_until = now_ms();
    *out = (plat_transport *)&g_link[port];
    return WP_OK;
}

wp_status plat_transport_read(plat_transport *t, u8 *out, u32 out_cap,
                               u32 timeout_ms, u32 *out_len)
{
    ql_link *l = (ql_link *)t;
    u32 n = 0;
    char c;
    int r;

    if (out_len != NULL) *out_len = 0;
    if (l == NULL || l->ch < 0 || out_len == NULL) return WP_ERR;
    if (out_cap == 0) return WP_OK;
    r = io_fbyte(l->ch, frames(timeout_ms), &c);
    if (r == ERR_NC) return WP_TIMEOUT;
    if (r < 0) return WP_ERR;
    out[n++] = (u8)c;
    while (n < out_cap && io_fbyte(l->ch, 0, &c) >= 0) out[n++] = (u8)c;
    *out_len = n;
    return WP_OK;
}

wp_status plat_transport_write(plat_transport *t, const u8 *data, u32 len,
                                u32 timeout_ms)
{
    ql_link *l = (ql_link *)t;
    u32 done = 0;

    if (l == NULL || l->ch < 0) return WP_ERR;
    while (done < len) {
        u32 piece = len - done > 256u ? 256u : len - done;
        int r = io_sstrg(l->ch, frames(timeout_ms), (void *)(data + done), (short)piece);
        if (r > 0) { done += (u32)r; continue; }     /* progress: the clock starts again */
        if (r == 0 || r == ERR_NC) return WP_TIMEOUT;
        return WP_ERR;
    }
    /* A byte is ten bits on the line. */
    l->drain_until = now_ms() + (len * 10000uL) / l->baud + 40uL;
    return WP_OK;
}

u32 plat_transport_speeds(plat_transport *t, u32 *rates, u32 cap, u32 *current)
{
    ql_link *l = (ql_link *)t;
    u32 i;

    if (current != NULL) *current = 0;
    if (l == NULL || l->ch < 0) return 0;
    if (current != NULL) *current = l->baud;
    for (i = 0; i < N_RATES && i < cap; i++) rates[i] = g_rates[i];
    return i;
}

wp_status plat_transport_set_speed(plat_transport *t, u32 baud)
{
    ql_link *l = (ql_link *)t;

    if (l == NULL || l->ch < 0) return WP_ERR;
    if (!rate_listed(baud)) return WP_RANGE;
    /* QDOS cannot say when its queue has gone out: wait as long as the
       last write takes on the line. */
    while ((i32)(now_ms() - l->drain_until) < 0) mt_susjb((jobid_t)-1, 1, NULL);
    mt_baud((long)baud);
    l->baud = baud;
    return WP_OK;
}

void plat_transport_close(plat_transport *t)
{
    ql_link *l = (ql_link *)t;

    if (l == NULL || l->ch < 0) return;
    while ((i32)(now_ms() - l->drain_until) < 0) mt_susjb((jobid_t)-1, 1, NULL);
    io_close(l->ch);
    l->ch = -1;
}

u32 plat_serial_ports(plat_serial_port *out, u32 cap)
{
    static const char *names[2] = { "ser1", "ser2" };
    static const char *labels[2] = { "SER1", "SER2" };
    u32 i;

    if (out == NULL) return 0;
    for (i = 0; i < 2 && i < cap; i++) {
        strcpy(out[i].name, names[i]);
        strcpy(out[i].label, labels[i]);
        out[i].flags = (u8)((i == 0 ? PLAT_PORT_CURRENT : 0) | (g_link[i].ch >= 0 ? PLAT_PORT_BUSY : 0));
    }
    return i;
}

u32 plat_serial_port_speeds(const char *name, u32 *rates, u32 cap, u32 *hard_from)
{
    u32 i;

    if (hard_from != NULL) *hard_from = 0;
    if (name == NULL || port_of(name, strlen(name)) < 0) return 0;
    for (i = 0; i < N_RATES && i < cap; i++) rates[i] = g_rates[i];
    return i;
}

wp_bool plat_network_available(void)
{
    return WP_FALSE;
}
