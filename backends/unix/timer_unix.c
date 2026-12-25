/* SPDX-License-Identifier: LGPL-2.1-or-later */
#include <sys/types.h>
#include <sys/times.h>
#include <limits.h>
#include <poll.h>
#include <unistd.h>
#include <time.h>
#include "platform.h"

/* SVR4.0 has no clock_gettime. times() counts clock ticks since some past
   moment and no one sets it back, which gettimeofday's clock can be. */
u32 plat_ticks_ms(void)
{
    static u32 hz = 0;
    struct tms t;
    u32 now;

    if (hz == 0) {
        long v = sysconf(_SC_CLK_TCK);
        hz = v > 0 ? (u32)v : 100u;
    }
    now = (u32)times(&t);
    /* Whole seconds and the rest apart, so the product stays in 32 bits. */
    return now / hz * 1000u + now % hz * 1000u / hz;
}

void plat_sleep_ms(u32 ms)
{
    (void)poll(NULL, 0, (int)ms);
}

wp_status plat_clock_now(plat_datetime *out)
{
    time_t t;
    struct tm *tm;

    if (out == NULL) return WP_ERR;
    t = time((time_t *)0);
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
