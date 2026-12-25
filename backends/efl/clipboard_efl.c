/* SPDX-License-Identifier: LGPL-2.1-or-later */
#include <stdlib.h>
#include <string.h>
#include "efl_internal.h"

/* The desktop's clipboard, as UTF-8 text. What was copied here is kept
   while this program still holds the clipboard, so its own paste needs
   no round trip; anyone else's text is asked for and waited on. With no
   window yet (a test) the kept copy is the whole clipboard. */

static u8 *g_kept = NULL;
static u32 g_kept_len = 0;
static wp_bool g_ours = WP_FALSE;

static void lost_cb(void *data, Elm_Sel_Type sel)
{
    WP_UNUSED(data); WP_UNUSED(sel);
    g_ours = WP_FALSE;
}

wp_status plat_clipboard_set_text(const u8 *utf8, u32 len)
{
    u8 *copy = (u8 *)malloc((size_t)len + 1);

    if (copy == NULL) return WP_NOMEM;
    if (len > 0) memcpy(copy, utf8, len);
    copy[len] = 0;
    free(g_kept);
    g_kept = copy;
    g_kept_len = len;
    if (efl_window() != NULL) {
        g_ours = (wp_bool)(elm_cnp_selection_set(efl_window(), ELM_SEL_TYPE_CLIPBOARD, ELM_SEL_FORMAT_TEXT,
                                                 g_kept, (size_t)len) == EINA_TRUE);
        if (g_ours) elm_cnp_selection_loss_callback_set(efl_window(), ELM_SEL_TYPE_CLIPBOARD, lost_cb, NULL);
    }
    return WP_OK;
}

static u8 *g_got;
static u32 g_got_len;
static int g_got_done;

static Eina_Bool got_cb(void *data, Evas_Object *o, Elm_Selection_Data *ev)
{
    WP_UNUSED(data); WP_UNUSED(o);
    if (g_got_done) return EINA_TRUE;
    if (ev != NULL && ev->data != NULL && ev->len > 0) {
        g_got = (u8 *)malloc(ev->len);
        if (g_got != NULL) { memcpy(g_got, ev->data, ev->len); g_got_len = (u32)ev->len; }
    }
    while (g_got_len > 0 && g_got[g_got_len - 1u] == 0) g_got_len--;
    g_got_done = 1;
    return EINA_TRUE;
}

/* The program holding the clipboard may have gone, or hung. */
static Eina_Bool late_cb(void *data)
{
    WP_UNUSED(data);
    g_got_done = 1;
    return ECORE_CALLBACK_RENEW;
}

static void fetch(void)
{
    Ecore_Timer *t;

    free(g_got);
    g_got = NULL;
    g_got_len = 0;
    g_got_done = 0;
    if (elm_cnp_selection_get(efl_window(), ELM_SEL_TYPE_CLIPBOARD, ELM_SEL_FORMAT_TEXT, got_cb, NULL) != EINA_TRUE) {
        g_got_done = 1;
        return;
    }
    t = ecore_timer_add(1.0, late_cb, NULL);
    efl_wait(&g_got_done);
    ecore_timer_del(t);
}

wp_status plat_clipboard_get_text(u8 *out, u32 out_cap, u32 *out_len)
{
    const u8 *from = g_kept;
    u32 n = g_kept_len;

    *out_len = 0;
    if (efl_window() != NULL && !g_ours) { fetch(); from = g_got; n = g_got_len; }
    if (n > out_cap) {
        n = out_cap;   /* not in the middle of a character */
        while (n > 0 && (from[n] & 0xC0u) == 0x80u) n--;
    }
    if (n > 0) memcpy(out, from, n);
    *out_len = n;
    return WP_OK;
}

wp_bool plat_clipboard_has_text(void)
{
    if (efl_window() == NULL || g_ours) return (wp_bool)(g_kept_len > 0);
    fetch();
    return (wp_bool)(g_got_len > 0);
}
