/* SPDX-License-Identifier: LGPL-2.1-or-later */
#include <string.h>

#include <exec/types.h>
#include <exec/libraries.h>
#include <intuition/intuition.h>
#include <intuition/intuitionbase.h>
#include <intuition/screens.h>
#include <graphics/rastport.h>
#include <graphics/text.h>
#include <libraries/gadtools.h>
#include <intuition/sghooks.h>
#include <devices/inputevent.h>
#include <utility/hooks.h>
#include <clib/alib_protos.h>
#include <utility/tagitem.h>
#include <proto/exec.h>
#include <proto/intuition.h>
#include <proto/graphics.h>
#include <proto/gadtools.h>

#include "platform.h"
#include "gadtools_internal.h"

/* The seam's dialogs on Intuition and GadTools alone (gadtools_internal.h):
   what Workbench 2.04 has, nothing more. */

struct Library *GadToolsBase = NULL;

static struct Window *g_win = NULL;
static const char *g_app = NULL;

wp_bool gadtools_open(void)
{
    if (GadToolsBase == NULL) GadToolsBase = OpenLibrary((CONST_STRPTR)"gadtools.library", 37);
    return (wp_bool)(GadToolsBase != NULL);
}

void gadtools_close(void)
{
    if (GadToolsBase != NULL) CloseLibrary(GadToolsBase);
    GadToolsBase = NULL;
}

void gadtools_set_window(struct Window *win, const char *app_name)
{
    g_win = win;
    g_app = app_name;
}

/* ---- The window behind, blocked ------------------------------------- */

static struct Requester g_block;
static int g_blocked = 0;

static wp_bool intuition_has(UWORD version)
{
    return (wp_bool)(((struct Library *)IntuitionBase)->lib_Version >= version);
}

static void block_window(void)
{
    if (g_win == NULL || g_blocked++ > 0) return;
    InitRequester(&g_block);
    if (!Request(&g_block, g_win)) {
        g_blocked = 0;
        return;
    }
    if (intuition_has(39)) SetWindowPointer(g_win, WA_BusyPointer, TRUE, TAG_DONE);
}

static void unblock_window(void)
{
    if (g_win == NULL || g_blocked == 0 || --g_blocked > 0) return;
    EndRequest(&g_block, g_win);
    if (intuition_has(39)) SetWindowPointer(g_win, TAG_DONE);
}

/* ---- Text --------------------------------------------------------------- */

/* UTF-8 to what the Amiga's fonts show (ISO-8859-1), NUL-terminated. */
static void to_native(const u8 *utf8, u32 len, char *out, u32 cap)
{
    u32 n = 0, unmapped = 0;

    if (cap == 0) return;
    if (utf8 != NULL && len > 0) {
        (void)plat_utf8_to_native(utf8, len, (u8 *)out, cap - 1, &n, &unmapped);
    }
    if (n > cap - 1) n = cap - 1;
    out[n] = '\0';
}

/* ---- The requester --------------------------------------------------- */

/* EasyRequest's gadget string is a format: '%' doubled, '_' dropped. */
static void easy_gadgets(const char *in, char *out, u32 cap)
{
    u32 o = 0;

    for (; *in != '\0' && o + 2 < cap; in++) {
        if (*in == '_') continue;
        if (*in == '%') out[o++] = '%';
        out[o++] = *in;
    }
    out[o] = '\0';
}

LONG gadtools_request(const char *title, const char *gadgets, const char *body)
{
    struct EasyStruct es;
    char g[256];
    ULONG args[1];
    LONG r;

    if (title == NULL) title = g_app;
    easy_gadgets(gadgets, g, (u32)sizeof(g));
    args[0] = (ULONG)body;
    es.es_StructSize = sizeof(es);
    es.es_Flags = 0;
    es.es_Title = (UBYTE *)title;
    es.es_TextFormat = (UBYTE *)"%s";      /* the body as an argument: '%' shown */
    es.es_GadgetFormat = (UBYTE *)g;
    block_window();
    r = EasyRequestArgs(g_win, &es, NULL, args);
    unblock_window();
    return r;
}

/* ---- plat_dialog_message ------------------------------------------ */

wp_status plat_dialog_message(plat_window *parent, plat_dialog_kind kind,
                               const u8 *utf8_msg, u32 len,
                               plat_dialog_result *out)
{
    char body[512];
    const char *gadgets;
    LONG r;

    WP_UNUSED(parent);
    to_native(utf8_msg, len, body, (u32)sizeof(body));
    gadgets = kind == PLAT_DIALOG_YESNO ? "Yes|No"
            : kind == PLAT_DIALOG_OKCANCEL ? "OK|Cancel" : "OK";
    r = gadtools_request(NULL, gadgets, body);
    if (out != NULL) {
        if (kind == PLAT_DIALOG_YESNO) *out = r == 1 ? PLAT_DR_YES : PLAT_DR_NO;
        else if (kind == PLAT_DIALOG_OKCANCEL) *out = r == 1 ? PLAT_DR_OK : PLAT_DR_CANCEL;
        else *out = PLAT_DR_OK;
    }
    return WP_OK;
}

/* ---- plat_dialog_choice ------------------------------------------- */

/* A gadget an option. EasyRequest numbers them 1, 2, ... from the left and
   gives the rightmost 0, its cancel answer, so a choice has a Cancel of
   its own on the right, or its last option could never be picked -- the
   caller's own "Cancel" (platform.h's rule) where it gives one. The
   question is the body, under the program's name. */
wp_status plat_dialog_choice(plat_window *parent,
                              const u8 *title_utf8, u32 title_len,
                              const u8 * const *option_labels_utf8,
                              const u32 *option_label_lens,
                              u32 option_count, u32 default_index,
                              wp_bool *out_cancelled, u32 *out_index)
{
    char gadgets[256];
    char body[512];
    char label[64];
    u32 i, pos, n;
    u32 caller_cancel = option_count;     /* none */
    LONG r;

    WP_UNUSED(parent);
    WP_UNUSED(default_index);

    if (option_count > 1) {
        for (i = 0; i < option_count; i++) {
            if (option_label_lens[i] == 6u && memcmp(option_labels_utf8[i], "Cancel", 6) == 0) {
                caller_cancel = i;
                break;
            }
        }
    }

    pos = 0;
    for (i = 0; i < option_count; i++) {
        if (i == caller_cancel) continue;
        to_native(option_labels_utf8[i], option_label_lens[i], label, (u32)sizeof(label));
        n = (u32)strlen(label);
        if (pos > 0 && pos < sizeof(gadgets) - 1) gadgets[pos++] = '|';
        if (pos + n > sizeof(gadgets) - 1) n = (u32)sizeof(gadgets) - 1 - pos;
        memcpy(gadgets + pos, label, n);
        pos += n;
    }
    if (option_count > 1 && pos + 7 < sizeof(gadgets)) {
        memcpy(gadgets + pos, "|Cancel", 7);
        pos += 7;
    }
    gadgets[pos] = '\0';

    to_native(title_utf8, title_len, body, (u32)sizeof(body));
    r = gadtools_request(NULL, gadgets, body);
    if (option_count <= 1) {
        /* A lone gadget answers 0: a message, read. */
        if (out_cancelled != NULL) *out_cancelled = WP_FALSE;
        if (out_index != NULL) *out_index = 0;
        return WP_OK;
    }
    if (r <= 0) {
        if (out_cancelled != NULL) *out_cancelled = WP_TRUE;
        return WP_OK;
    }
    if (out_cancelled != NULL) *out_cancelled = WP_FALSE;
    if (out_index != NULL) {
        *out_index = (u32)(r - 1);
        if (*out_index >= caller_cancel) (*out_index)++;   /* past the caller's Cancel */
    }
    return WP_OK;
}

/* ---- plat_dialog_form --------------------------------------------- */

/* Gadget IDs: OK, Cancel, then a field's. */
#define GT_ID_OK      1
#define GT_ID_CANCEL  2
#define GT_ID_FIELD   10
#define GT_CODE_TAB   0x09
#define GT_CODE_HELP  0x5F
#define GT_KEY_ESC    0x1B
#define GT_KEY_RETURN 0x0D
#define GT_MAX_OPTIONS 16
#define GT_FIELD_CHARS 28     /* a text field this many 'n's wide */

/* Escape in a text field: Intuition's own editing ignores it, so this
   edit hook ends the field on it with GT_KEY_ESC as the GADGETUP's code,
   the text left as it was, and the form reads that as Cancel. Called
   through amiga.lib's HookEntry, so a plain C function. */
#define GT_RAW_ESC 0x45

static ULONG esc_hook(struct Hook *hook, struct SGWork *sgw, ULONG *msg)
{
    (void)hook;
    if (msg == NULL || *msg != SGH_KEY) return 0;
    if (sgw->IEvent != NULL && sgw->IEvent->ie_Class == IECLASS_RAWKEY &&
        sgw->IEvent->ie_Code == GT_RAW_ESC) {
        sgw->Actions = (sgw->Actions | SGA_END) & ~SGA_USE;
        sgw->Code = GT_KEY_ESC;
    }
    return ~0UL;
}

static struct Hook g_esc_hook;

static UWORD text_width(struct RastPort *rp, const char *s)
{
    return (UWORD)TextLength(rp, (CONST_STRPTR)s, (ULONG)strlen(s));
}

wp_status plat_dialog_form(plat_window *parent,
                            const u8 *title_utf8, u32 title_len,
                            plat_form_field *fields, u32 count,
                            wp_bool *out_cancelled)
{
    static char title[80];
    static STRPTR options[PLAT_FORM_MAX_FIELDS][GT_MAX_OPTIONS + 1];
    struct Gadget *gadget[PLAT_FORM_MAX_FIELDS];
    UWORD chosen[PLAT_FORM_MAX_FIELDS];
    struct Gadget *glist = NULL, *g;
    struct NewGadget ng;
    struct Screen *scr, *locked = NULL;
    struct TextAttr *ta;
    struct TextFont *font;
    struct RastPort rp;
    struct Window *win;
    APTR vi;
    UWORD label_w = 0, field_w, button_w, row_h, left, top, w, h, i, k;
    WORD wx, wy;
    int done = 0;               /* 1 OK, -1 Cancel */

    WP_UNUSED(parent);
    if (fields == NULL || count == 0 || count > PLAT_FORM_MAX_FIELDS) return WP_RANGE;
    if (GadToolsBase == NULL) return WP_UNSUPPORTED;     /* gadtools_open() not called */
    to_native(title_utf8, title_len, title, (u32)sizeof(title));

    scr = g_win != NULL ? g_win->WScreen : (locked = LockPubScreen(NULL));
    if (scr == NULL) return WP_NOMEM;
    vi = GetVisualInfo(scr, TAG_DONE);
    ta = scr->Font;
    font = OpenFont(ta);
    if (vi == NULL || font == NULL) {
        if (font != NULL) CloseFont(font);
        if (vi != NULL) FreeVisualInfo(vi);
        if (locked != NULL) UnlockPubScreen(NULL, locked);
        return WP_NOMEM;
    }

    /* Measured in the screen's font, which GadTools draws them in. */
    InitRastPort(&rp);
    SetFont(&rp, font);
    field_w = (UWORD)(GT_FIELD_CHARS * text_width(&rp, "n"));
    for (i = 0; i < count; i++) {
        UWORD lw = text_width(&rp, fields[i].label != NULL ? fields[i].label : "");
        if (lw > label_w) label_w = lw;
        if (fields[i].kind == PLAT_FORM_CHOICE) {
            u32 m = fields[i].option_count < GT_MAX_OPTIONS ? fields[i].option_count : GT_MAX_OPTIONS;
            for (k = 0; k < m; k++) {
                UWORD ow = (UWORD)(text_width(&rp, fields[i].options[k]) + 32);   /* and the cycle glyph */
                if (ow > field_w) field_w = ow;
                options[i][k] = (STRPTR)fields[i].options[k];
            }
            options[i][m] = NULL;
            chosen[i] = (UWORD)(fields[i].index < m ? fields[i].index : 0);
        }
    }
    button_w = text_width(&rp, "Cancel");
    if (text_width(&rp, "OK") > button_w) button_w = text_width(&rp, "OK");
    button_w = (UWORD)(button_w + 24);
    CloseFont(font);
    row_h = (UWORD)(ta->ta_YSize + 6);
    left = (UWORD)(scr->WBorLeft + 8 + label_w + 8);
    top = (UWORD)(scr->WBorTop + ta->ta_YSize + 1 + 6);

    g_esc_hook.h_Entry = (ULONG (*)())HookEntry;
    g_esc_hook.h_SubEntry = (ULONG (*)())esc_hook;
    g_esc_hook.h_Data = NULL;
    g = CreateContext(&glist);
    memset(&ng, 0, sizeof(ng));
    ng.ng_TextAttr = ta;
    ng.ng_VisualInfo = vi;
    for (i = 0; i < count && g != NULL; i++) {
        ng.ng_LeftEdge = (WORD)left;
        ng.ng_TopEdge = (WORD)(top + i * (row_h + 3));
        ng.ng_Width = (WORD)field_w;
        ng.ng_Height = (WORD)row_h;
        ng.ng_GadgetText = (UBYTE *)(fields[i].label != NULL ? fields[i].label : "");
        ng.ng_GadgetID = (UWORD)(GT_ID_FIELD + i);
        ng.ng_Flags = PLACETEXT_LEFT;
        if (fields[i].kind == PLAT_FORM_CHOICE) {
            g = CreateGadget(CYCLE_KIND, g, &ng,
                             GTCY_Labels, (ULONG)options[i],
                             GTCY_Active, (ULONG)chosen[i],
                             TAG_DONE);
        } else {
            g = CreateGadget(STRING_KIND, g, &ng,
                             GTST_String, (ULONG)(fields[i].text != NULL ? fields[i].text : ""),
                             GTST_MaxChars, (ULONG)(PLAT_FORM_TEXT_MAX + 1),
                             GTST_EditHook, (ULONG)&g_esc_hook,
                             GA_TabCycle, TRUE,
                             TAG_DONE);
        }
        gadget[i] = g;
    }
    ng.ng_TopEdge = (WORD)(top + count * (row_h + 3) + 4);
    ng.ng_Width = (WORD)button_w;
    ng.ng_Flags = PLACETEXT_IN;
    if (g != NULL) {
        ng.ng_LeftEdge = (WORD)(scr->WBorLeft + 8);
        ng.ng_GadgetText = (UBYTE *)"_OK";
        ng.ng_GadgetID = GT_ID_OK;
        g = CreateGadget(BUTTON_KIND, g, &ng, GT_Underscore, '_', TAG_DONE);
    }
    if (g != NULL) {
        ng.ng_LeftEdge = (WORD)(left + field_w - button_w);
        ng.ng_GadgetText = (UBYTE *)"_Cancel";
        ng.ng_GadgetID = GT_ID_CANCEL;
        g = CreateGadget(BUTTON_KIND, g, &ng, GT_Underscore, '_', TAG_DONE);
    }

    w = (UWORD)(left + field_w + 8 + scr->WBorRight);
    h = (UWORD)(ng.ng_TopEdge + row_h + 6 + scr->WBorBottom);
    if (g_win != NULL) {
        wx = (WORD)(g_win->LeftEdge + ((WORD)g_win->Width - (WORD)w) / 2);
        wy = (WORD)(g_win->TopEdge + ((WORD)g_win->Height - (WORD)h) / 2);
    } else {
        wx = (WORD)(((WORD)scr->Width - (WORD)w) / 2);
        wy = (WORD)(((WORD)scr->Height - (WORD)h) / 2);
    }
    if (wx + (WORD)w > scr->Width) wx = (WORD)(scr->Width - w);
    if (wy + (WORD)h > scr->Height) wy = (WORD)(scr->Height - h);
    if (wx < 0) wx = 0;
    if (wy < 0) wy = 0;

    win = NULL;
    if (g != NULL) {
        win = OpenWindowTags(NULL,
                             WA_Left, (ULONG)wx, WA_Top, (ULONG)wy,
                             WA_Width, (ULONG)w, WA_Height, (ULONG)h,
                             WA_Title, (ULONG)title,
                             WA_CustomScreen, (ULONG)scr,
                             WA_Gadgets, (ULONG)glist,
                             WA_DragBar, TRUE,
                             WA_DepthGadget, TRUE,
                             WA_CloseGadget, TRUE,
                             WA_Activate, TRUE,
                             WA_SimpleRefresh, TRUE,
                             WA_IDCMP, (ULONG)(BUTTONIDCMP | STRINGIDCMP | CYCLEIDCMP |
                                               IDCMP_CLOSEWINDOW | IDCMP_VANILLAKEY |
                                               IDCMP_REFRESHWINDOW),
                             TAG_DONE);
    }
    if (win == NULL) {
        FreeGadgets(glist);
        FreeVisualInfo(vi);
        if (locked != NULL) UnlockPubScreen(NULL, locked);
        return WP_NOMEM;
    }
    block_window();
    GT_RefreshWindow(win, NULL);
    for (i = 0; i < count; i++) {
        if (fields[i].kind != PLAT_FORM_CHOICE) {
            /* The cursor after the text, to add to it, as typing expects. */
            struct StringInfo *si = (struct StringInfo *)gadget[i]->SpecialInfo;
            si->BufferPos = si->NumChars;
            ActivateGadget(gadget[i], win, NULL);
            break;
        }
    }

    while (!done) {
        struct IntuiMessage *m;

        Wait(1UL << win->UserPort->mp_SigBit);
        while (!done && (m = GT_GetIMsg(win->UserPort)) != NULL) {
            ULONG cls = m->Class;
            UWORD code = m->Code;
            struct Gadget *hit = (struct Gadget *)m->IAddress;

            GT_ReplyIMsg(m);
            switch (cls) {
            case IDCMP_CLOSEWINDOW:
                done = -1;
                break;
            case IDCMP_VANILLAKEY:
                /* Keys reach here only when no text field has them. */
                if (code == GT_KEY_ESC || code == 'c' || code == 'C') done = -1;
                else if (code == GT_KEY_RETURN || code == 'o' || code == 'O') done = 1;
                break;
            case IDCMP_GADGETUP:
                k = hit->GadgetID;
                if (k == GT_ID_OK) done = 1;
                else if (k == GT_ID_CANCEL) done = -1;
                else if (k >= GT_ID_FIELD && k < GT_ID_FIELD + count) {
                    if (fields[k - GT_ID_FIELD].kind == PLAT_FORM_CHOICE) {
                        chosen[k - GT_ID_FIELD] = code;          /* the cycle's new entry */
                    } else if (code == GT_KEY_ESC) {
                        done = -1;                               /* Escape, by esc_hook */
                    } else if (code != GT_CODE_TAB && code != GT_CODE_HELP) {
                        done = 1;                                /* Return in a text field */
                    }
                }
                break;
            case IDCMP_REFRESHWINDOW:
                GT_BeginRefresh(win);
                GT_EndRefresh(win, TRUE);
                break;
            default:
                break;
            }
        }
    }

    if (done > 0) {
        for (i = 0; i < count; i++) {
            if (fields[i].kind == PLAT_FORM_CHOICE) {
                if ((u32)chosen[i] < fields[i].option_count) fields[i].index = (u32)chosen[i];
            } else if (fields[i].text != NULL && fields[i].text_cap > 0) {
                /* A STRING_KIND's buffer, read as 2.04 allows (GT_GetGadgetAttrs is V39). */
                const char *t = (const char *)((struct StringInfo *)gadget[i]->SpecialInfo)->Buffer;
                u32 n;
                if (t == NULL) t = "";
                n = (u32)strlen(t);
                if (n > PLAT_FORM_TEXT_MAX) n = PLAT_FORM_TEXT_MAX;
                if (n > fields[i].text_cap - 1) n = fields[i].text_cap - 1;
                memcpy(fields[i].text, t, n);
                fields[i].text[n] = '\0';
            }
        }
    }
    CloseWindow(win);
    unblock_window();
    FreeGadgets(glist);
    FreeVisualInfo(vi);
    if (locked != NULL) UnlockPubScreen(NULL, locked);
    if (out_cancelled != NULL) *out_cancelled = (wp_bool)(done <= 0);
    return WP_OK;
}
