/* SPDX-License-Identifier: LGPL-2.1-or-later */
#include <stddef.h>
#include "platform.h"

/* The byte link. Not there yet on the Spectrum: the Interface 1's
   RS-232 port, the 128's RS232/MIDI socket and the Next's UART (and
   its Wi-Fi module) each want their own code, which comes next. Until
   then the backend lists no serial port and opens nothing, so a
   program that would use one says it has no link, as it does on a
   machine without a port. */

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

wp_bool plat_network_available(void)
{
    return WP_FALSE;
}
