/* SPDX-License-Identifier: LGPL-2.1-or-later */
#include <time.h>
#include "platform.h"
#include "timer_host.h"

static u32 g_bias = 0;

/* Test hook (timer_host.h): shifts every later reading by `bias`, so a
   test can stand the clock a few milliseconds short of the u32 wrap. */
void timer_host_set_bias(u32 bias)
{
    g_bias = bias;
}

u32 plat_ticks_ms(void)
{
    struct timespec ts;

    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (u32)((u32)ts.tv_sec * 1000u + (u32)(ts.tv_nsec / 1000000L)) + g_bias;
}

void plat_sleep_ms(u32 ms)
{
    struct timespec ts;

    ts.tv_sec = (time_t)(ms / 1000u);
    ts.tv_nsec = (long)((ms % 1000u) * 1000000L);
    nanosleep(&ts, NULL);
}

static plat_datetime g_fixed;
static wp_bool g_clock_fixed = WP_FALSE;

void timer_host_set_clock(const void *fixed)
{
    if (fixed == NULL) { g_clock_fixed = WP_FALSE; return; }
    g_fixed = *(const plat_datetime *)fixed;
    g_clock_fixed = WP_TRUE;
}

wp_status plat_clock_now(plat_datetime *out)
{
    time_t t;
    struct tm *tm;

    if (out == NULL) return WP_ERR;
    if (g_clock_fixed) {
        if (g_fixed.year == 0) return WP_UNSUPPORTED;
        *out = g_fixed;
        return WP_OK;
    }
    t = time(NULL);
    tm = localtime(&t);
    if (tm == NULL) return WP_UNSUPPORTED;
    out->year = (u16)(tm->tm_year + 1900);
    out->month = (u8)(tm->tm_mon + 1);
    out->day = (u8)tm->tm_mday;
    out->hour = (u8)tm->tm_hour;
    out->minute = (u8)tm->tm_min;
    out->second = (u8)(tm->tm_sec > 59 ? 59 : tm->tm_sec);
    out->_pad = 0;
    return WP_OK;
}
