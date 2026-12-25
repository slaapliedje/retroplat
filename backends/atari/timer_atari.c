/* SPDX-License-Identifier: LGPL-2.1-or-later */
#include <time.h>
#include <osbind.h>
#include "platform.h"

/* mintlib's clock() reads the ST's 200Hz system tick. Integer math only
   (no floats) -- CLOCKS_PER_SEC is a small integer constant here, not
   worth pulling in softfloat for.

   Scaled by dividing first and carrying the remainder, rather than the
   obvious c * 1000 / CLOCKS_PER_SEC: that multiply overflows 32 bits at
   c = 4,294,967 ticks, which at 200 Hz is about six hours of uptime --
   after which plat_ticks_ms stops being monotonic and starts answering
   nonsense, in a document the machine's owner has had open all day. This
   form holds until the millisecond count itself runs out of u32, at
   forty-nine days. gem4xe found it at CLOCKS_PER_SEC 1000, where the
   same line fails after seventy-one minutes (timer_gem4xe.c). */

u32 plat_ticks_ms(void)
{
    u32 c = (u32)clock();

    return (c / (u32)CLOCKS_PER_SEC) * 1000UL
         + ((c % (u32)CLOCKS_PER_SEC) * 1000UL) / (u32)CLOCKS_PER_SEC;
}

void plat_sleep_ms(u32 ms)
{
    clock_t start = clock();
    clock_t target_ticks = (clock_t)((ms / 1000UL) * (u32)CLOCKS_PER_SEC
                                     + ((ms % 1000UL) * (u32)CLOCKS_PER_SEC)
                                       / 1000UL);

    while ((clock() - start) < target_ticks) {
        /* Busy-wait: no MiNT/FreeMiNT Fsleep()-style yield is assumed
           available on plain TOS. Sleep durations in this app are short
           and rare (no offload device is wired up yet -- T6.3 -- so
           nothing currently calls this with a large ms).

           Correct here and NOT on gem4xe, where the AES is cooperative
           and a spin that never calls it starves the accessories for the
           whole span -- hence timer_gem4xe.c rather than an #ifdef. */
    }
}

/* GEMDOS Tgetdate (0x2A) and Tgettime (0x2C): the date as year-1980 in
   bits 15-9, month 8-5, day 4-0; the time as hours 15-11, minutes 10-5
   and seconds/2 in 4-0. */
wp_status plat_clock_now(plat_datetime *out)
{
    u16 d, t;

    if (out == NULL) return WP_ERR;
    d = (u16)Tgetdate();
    t = (u16)Tgettime();
    out->year = (u16)(1980u + ((d >> 9) & 0x7Fu));
    out->month = (u8)((d >> 5) & 0x0Fu);
    out->day = (u8)(d & 0x1Fu);
    out->hour = (u8)((t >> 11) & 0x1Fu);
    out->minute = (u8)((t >> 5) & 0x3Fu);
    out->second = (u8)((t & 0x1Fu) * 2u);
    out->_pad = 0;
    if (out->month < 1 || out->month > 12 || out->day < 1) return WP_UNSUPPORTED;
    return WP_OK;
}
