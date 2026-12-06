/* SPDX-License-Identifier: LGPL-2.1-or-later */
#include <string.h>
#include <X11/Intrinsic.h>
#include <Xm/Xm.h>
#include <Xm/CutPaste.h>
#include "platform.h"
#include "motif_internal.h"

/* The clipboard through Motif's own (XmClipboard*, the CLIPBOARD
   selection), so text cut here pastes into an xterm or another Motif
   program and theirs pastes here. The format is STRING, which X defines
   as ISO-8859-1.

   What leaves for X is the Latin-1 rendering; a copy of the UTF-8 is
   kept, and when the clipboard still holds exactly what was put there
   that copy is what comes back -- so Greek, Cyrillic or Japanese cut and
   pasted within RetroWP survive, though another program sees '?' for
   them. With no display (the shell not up yet, or a test) the kept copy
   is the whole clipboard. */

#define CLIP_CAP 32768u

static u8 g_utf8[CLIP_CAP];
static u32 g_utf8_len = 0;
static char g_latin[CLIP_CAP];
static u32 g_latin_len = 0;
static wp_bool g_have = WP_FALSE;

static wp_bool clip_window(Display **dpy, Window *win)
{
    Widget top = motif_toplevel();

    if (top == NULL || !XtIsRealized(top)) return WP_FALSE;
    *dpy = XtDisplay(top);
    *win = XtWindow(top);
    return WP_TRUE;
}

wp_status plat_clipboard_set_text(const u8 *utf8, u32 len)
{
    Display *dpy;
    Window win;
    u32 unmapped;

    if (len > CLIP_CAP) len = CLIP_CAP;
    memcpy(g_utf8, utf8, len);
    g_utf8_len = len;
    g_latin_len = 0;
    (void)plat_utf8_to_native(utf8, len, (u8 *)g_latin, CLIP_CAP, &g_latin_len, &unmapped);
    g_have = WP_TRUE;

    if (clip_window(&dpy, &win)) {
        long item = 0;
        XmString label = XmStringCreateLtoR("text", XmSTRING_DEFAULT_CHARSET);
        int st, tries = 0;

        do {   /* another client may hold the lock a moment */
            st = XmClipboardStartCopy(dpy, win, label, CurrentTime, NULL, NULL, &item);
        } while (st == ClipboardLocked && ++tries < 50);
        XmStringFree(label);
        if (st != ClipboardSuccess) return WP_OK;   /* the kept copy still holds it */
        (void)XmClipboardCopy(dpy, win, item, "STRING", g_latin, (unsigned long)g_latin_len,
                              (motif_clip_id)0, (motif_clip_id *)NULL);
        (void)XmClipboardEndCopy(dpy, win, item);
    }
    return WP_OK;
}

/* What X's clipboard holds as STRING, into buf; WP_FALSE if nothing (or
   no display). */
static wp_bool x_clip_get(char *buf, u32 cap, u32 *got)
{
    Display *dpy;
    Window win;
    unsigned long length = 0, out = 0;
    motif_clip_id priv = 0;
    int st, tries = 0;

    *got = 0;
    if (!clip_window(&dpy, &win)) return WP_FALSE;
    do {
        st = XmClipboardInquireLength(dpy, win, "STRING", &length);
    } while (st == ClipboardLocked && ++tries < 50);
    if (st != ClipboardSuccess || length == 0) return WP_FALSE;
    if (length > cap) length = cap;
    tries = 0;
    do {
        st = XmClipboardRetrieve(dpy, win, "STRING", buf, length, &out, &priv);
    } while (st == ClipboardLocked && ++tries < 50);
    if (st != ClipboardSuccess && st != ClipboardTruncate) return WP_FALSE;
    *got = (u32)out;
    return WP_TRUE;
}

static char g_x[CLIP_CAP];

wp_status plat_clipboard_get_text(u8 *out, u32 out_cap, u32 *out_len)
{
    u32 got = 0;

    *out_len = 0;
    if (x_clip_get(g_x, CLIP_CAP, &got) &&
        !(g_have && got == g_latin_len && memcmp(g_x, g_latin, got) == 0)) {
        /* Someone else's: Latin-1 into UTF-8. */
        return plat_native_to_utf8((const u8 *)g_x, got, out, out_cap, out_len);
    }
    if (!g_have) return WP_OK;
    {
        u32 n = g_utf8_len < out_cap ? g_utf8_len : out_cap;
        memcpy(out, g_utf8, n);
        *out_len = n;
    }
    return WP_OK;
}

wp_bool plat_clipboard_has_text(void)
{
    Display *dpy;
    Window win;
    unsigned long length = 0;

    if (clip_window(&dpy, &win) &&
        XmClipboardInquireLength(dpy, win, "STRING", &length) == ClipboardSuccess && length > 0)
        return WP_TRUE;
    return g_have;
}
