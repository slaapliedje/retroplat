/* SPDX-License-Identifier: LGPL-2.1-or-later */
#include <stdlib.h>
#include <qdos.h>
#include "platform.h"
#include "tcell_ql.h"

/* Memory, the clock and the clipboard on a QL.

   Memory is C68's malloc, which takes it from QDOS's common heap as the
   program needs it. A sleep is QDOS suspending the job, so other jobs
   run meanwhile.

   The clock is a count of frames (50 a second) kept by a routine on
   QDOS's poll list (MT.LPOLL), which QDOS calls at every frame's
   interrupt: C68's clock() does not move while a job sleeps, and the
   QL's own clock counts whole seconds. The routine is four words of
   68000 code -- addq.l #1,(counter).l; rts, the counter's address
   written into it -- so it depends on no register QDOS hands it. It is
   in a block of the common heap owned by job 0, past the block's first
   16 bytes (QDOS's), so a program killed before it unlinks it leaves
   QDOS calling memory that is still there, not memory given to another
   job. */

void *mem_alloc(u32 size)
{
    if (size == 0) size = 1;
    return malloc((size_t)size);
}

void *mem_realloc(void *ptr, u32 old_size, u32 new_size)
{
    WP_UNUSED(old_size);
    if (ptr == NULL) return mem_alloc(new_size);
    if (new_size == 0) { mem_free(ptr); return NULL; }
    return realloc(ptr, (size_t)new_size);
}

void mem_free(void *ptr)
{
    if (ptr != NULL) free(ptr);
}

typedef struct {
    u8 qdos[16];                /* the heap block's header: QDOS's */
    QL_LINK_t link;             /* the next block, then the routine */
    volatile u32 frames;
    u16 code[4];
} frame_counter;

static frame_counter *g_fc = NULL;
static wp_bool g_fc_tried = WP_FALSE;

static void frames_stop(void)
{
    if (g_fc == NULL) return;
    mt_rpoll(&g_fc->link);
    mt_rechp(g_fc);
    g_fc = NULL;
}

u32 ql_frames(void)
{
    if (g_fc == NULL && !g_fc_tried) {
        long got;
        g_fc_tried = WP_TRUE;
        g_fc = (frame_counter *)mt_alchp((long)sizeof(frame_counter), &got, (jobid_t)0);
        if (g_fc != NULL && (long)g_fc > 0) {
            u32 at = (u32)&g_fc->frames;
            g_fc->frames = 0;
            g_fc->code[0] = 0x52B9u;            /* addq.l #1,(abs).l */
            g_fc->code[1] = (u16)(at >> 16);
            g_fc->code[2] = (u16)(at & 0xFFFFu);
            g_fc->code[3] = 0x4E75u;            /* rts */
            g_fc->link.l_next = NULL;
            g_fc->link.l_rtn = (void (*)())g_fc->code;
            mt_lpoll(&g_fc->link);
            atexit(frames_stop);
        } else {
            g_fc = NULL;
        }
    }
    if (g_fc != NULL) return g_fc->frames;
    return (u32)mt_rclck() * 50uL;              /* no heap: whole seconds */
}

u32 plat_ticks_ms(void)
{
    return ql_frames() * 20uL;
}

void plat_sleep_ms(u32 ms)
{
    u32 frames = (ms + 19uL) / 20uL;

    while (frames > 0) {
        timeout_t t = (timeout_t)(frames > 30000uL ? 30000 : frames);
        mt_susjb((jobid_t)-1, t, NULL);
        frames -= (u32)t;
    }
}

/* The clipboard: the program's own, which platform.h asks only to last
   the session. */
#define QL_CLIPBOARD_CAP 4096

static u8      g_clip[QL_CLIPBOARD_CAP];
static u32     g_clip_len = 0;
static wp_bool g_clip_has = WP_FALSE;

wp_status plat_clipboard_set_text(const u8 *utf8, u32 len)
{
    u32 i;

    if (len > QL_CLIPBOARD_CAP) return WP_RANGE;
    for (i = 0; i < len; i++) g_clip[i] = utf8[i];
    g_clip_len = len;
    g_clip_has = WP_TRUE;
    return WP_OK;
}

wp_status plat_clipboard_get_text(u8 *out, u32 out_cap, u32 *out_len)
{
    u32 n, i;

    if (!g_clip_has) { if (out_len) *out_len = 0; return WP_ERR; }
    n = g_clip_len < out_cap ? g_clip_len : out_cap;
    for (i = 0; i < n; i++) out[i] = g_clip[i];
    if (out_len) *out_len = n;
    return WP_OK;
}

wp_bool plat_clipboard_has_text(void)
{
    return g_clip_has;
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

/* QDOS's clock, MT.RCLCK: seconds since 1961-01-01, local time. 1961 to
   1970 is 3287 days. A QL whose clock was never set says 1961: shown as
   it is. */
wp_status plat_clock_now(plat_datetime *out)
{
    u32 s, days, rest;

    if (out == NULL) return WP_ERR;
    s = (u32)mt_rclck();
    days = s / 86400UL;
    rest = s % 86400UL;
    days_to_date((i32)days - 3287L, out);
    out->hour = (u8)(rest / 3600UL);
    out->minute = (u8)((rest / 60UL) % 60UL);
    out->second = (u8)(rest % 60UL);
    out->_pad = 0;
    return WP_OK;
}
