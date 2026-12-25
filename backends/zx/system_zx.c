/* SPDX-License-Identifier: LGPL-2.1-or-later */
#include <stdlib.h>
#include "platform.h"
#include "tcell_zx.h"

/* Memory, the clock and the clipboard on a Spectrum.

   Memory is z88dk's malloc. The program sets the heap up when it is
   built (z88dk's -DAMALLOC, or -pragma-define:CRT_STACK_SIZE=n for
   "all but n bytes of stack"); a block is at most 64 KB, the Z80's
   whole address space, and in practice far less. */

#define ZX_ALLOC_MAX 65000uL

void *mem_alloc(u32 size)
{
    if (size == 0) size = 1;
    if (size > ZX_ALLOC_MAX) return NULL;
    return malloc((size_t)size);
}

void *mem_realloc(void *ptr, u32 old_size, u32 new_size)
{
    void *p;
    u32 i, n;

    if (ptr == NULL) return mem_alloc(new_size);
    if (new_size == 0) { mem_free(ptr); return NULL; }
    if (new_size > ZX_ALLOC_MAX) return NULL;
    /* z88dk's classic library has no realloc that keeps the block: a
       new one, the contents, the old one freed. */
    p = mem_alloc(new_size);
    if (p == NULL) return NULL;
    n = old_size < new_size ? old_size : new_size;
    for (i = 0; i < n; i++) ((u8 *)p)[i] = ((u8 *)ptr)[i];
    mem_free(ptr);
    return p;
}

void mem_free(void *ptr)
{
    if (ptr != NULL) free(ptr);
}

/* The clock: the ROM's 50 Hz frame count, 20 ms a frame (a 60 Hz
   machine runs a sixth fast; the Spectrum was sold at 50). */
u32 plat_ticks_ms(void)
{
    return zx_frames() * 20uL;
}

void plat_sleep_ms(u32 ms)
{
    u32 until = zx_frames() + (ms + 19uL) / 20uL;

    while ((i32)(zx_frames() - until) < 0) {
#asm
        ei
        halt
#endasm
    }
}

/* The clipboard: one program at a time, so the program's own buffer
   (platform.h asks only that it last the session). */
#define ZX_CLIPBOARD_CAP 512

static u8      g_clip[ZX_CLIPBOARD_CAP];
static u16     g_clip_len = 0;
static wp_bool g_clip_has = WP_FALSE;

wp_status plat_clipboard_set_text(const u8 *utf8, u32 len)
{
    u16 i;

    if (len > ZX_CLIPBOARD_CAP) return WP_RANGE;
    for (i = 0; i < (u16)len; i++) g_clip[i] = utf8[i];
    g_clip_len = (u16)len;
    g_clip_has = WP_TRUE;
    return WP_OK;
}

wp_status plat_clipboard_get_text(u8 *out, u32 out_cap, u32 *out_len)
{
    u16 n, i;

    if (!g_clip_has) { if (out_len) *out_len = 0; return WP_ERR; }
    n = (u16)(g_clip_len < out_cap ? g_clip_len : out_cap);
    for (i = 0; i < n; i++) out[i] = g_clip[i];
    if (out_len) *out_len = n;
    return WP_OK;
}

wp_bool plat_clipboard_has_text(void)
{
    return g_clip_has;
}

/* A Spectrum has no clock to ask. (The Next has one, behind NextZXOS's
   M_GETDATE; not reached yet.) */
wp_status plat_clock_now(plat_datetime *out)
{
    (void)out;
    return WP_UNSUPPORTED;
}
