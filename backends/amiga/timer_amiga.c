/* SPDX-License-Identifier: LGPL-2.1-or-later */
#include <proto/dos.h>
#include <dos/dos.h>
#include "platform.h"

/* Real yielding Delay() (dos.library) -- unlike the Atari backend's
   busy-wait (only ever justified by plain TOS having no yield
   primitive), AmigaOS has always had one.

   AmigaDOS ticks are fixed at TICKS_PER_SECOND (dos/dos.h, = 50) by API
   contract -- this is a DOS-level scheduler tick, not tied to the
   video chipset's actual PAL/NTSC vblank rate, so no runtime detection
   is needed. DateStamp() gives whole days + minutes-since-midnight +
   ticks-within-the-minute; plat_ticks_ms tracks a delta from the first
   call (same relative-clock approach as the Atari backend's clock()
   wrapper) rather than trying to expose an absolute epoch. */

static wp_bool g_have_base = WP_FALSE;
static u32 g_base_ticks = 0;

static u32 total_ticks(void)
{
    struct DateStamp ds;

    DateStamp(&ds);
    return (((u32)ds.ds_Days * 24UL * 60UL) + (u32)ds.ds_Minute)
           * 60UL * (u32)TICKS_PER_SECOND + (u32)ds.ds_Tick;
}

u32 plat_ticks_ms(void)
{
    u32 t = total_ticks();

    if (!g_have_base) {
        g_base_ticks = t;
        g_have_base = WP_TRUE;
    }
    /* Divide first: (d * 1000) overflows u32 once d passes 4.29 million
       ticks -- under a day at 50 a second -- and the count then jumps
       instead of wrapping cleanly (platform.h). Split this way it is
       d * 1000 / TICKS_PER_SECOND modulo 2^32, which does. */
    {
        u32 d = t - g_base_ticks;
        return (d / (u32)TICKS_PER_SECOND) * 1000UL
             + ((d % (u32)TICKS_PER_SECOND) * 1000UL) / (u32)TICKS_PER_SECOND;
    }
}

void plat_sleep_ms(u32 ms)
{
    Delay((LONG)(ms * (u32)TICKS_PER_SECOND / 1000UL));
}

/* Days since 1970-01-01 to a date (Howard Hinnant's civil_from_days, in
   32-bit integers: good from 1970 to well past 2100). */
static void days_to_date(i32 z, plat_datetime *out)
{
    i32 era, doe, yoe, y, doy, mp, d, m;

    z += 719468L;
    era = (z >= 0 ? z : z - 146096L) / 146097L;
    doe = z - era * 146097L;
    yoe = (doe - doe / 1460L + doe / 36524L - doe / 146096L) / 365L;
    y = yoe + era * 400L;
    doy = doe - (365L * yoe + yoe / 4L - yoe / 100L);
    mp = (5L * doy + 2L) / 153L;
    d = doy - (153L * mp + 2L) / 5L + 1L;
    m = mp < 10L ? mp + 3L : mp - 9L;
    out->year = (u16)(y + (m <= 2L ? 1L : 0L));
    out->month = (u8)m;
    out->day = (u8)d;
}

/* AmigaDOS's DateStamp: days since 1978-01-01, minutes since midnight
   and 50ths of a second -- local time, as Prefs set it. */
wp_status plat_clock_now(plat_datetime *out)
{
    struct DateStamp ds;
    u32 mins;

    if (out == NULL) return WP_ERR;
    DateStamp(&ds);
    days_to_date((i32)ds.ds_Days + 2922L, out);   /* 1978-01-01 is day 2922 */
    mins = (u32)ds.ds_Minute;
    out->hour = (u8)(mins / 60u);
    out->minute = (u8)(mins % 60u);
    out->second = (u8)((u32)ds.ds_Tick / (u32)TICKS_PER_SECOND);
    if (out->second > 59) out->second = 59;
    out->_pad = 0;
    return WP_OK;
}
