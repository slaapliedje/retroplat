/* SPDX-License-Identifier: LGPL-2.1-or-later */
#include <string.h>

#include <exec/types.h>
#include <exec/lists.h>
#include <exec/nodes.h>
#include <intuition/intuition.h>
#include <intuition/intuitionbase.h>
#include <intuition/classusr.h>
#include <intuition/gadgetclass.h>
#include <utility/tagitem.h>
#include <classes/window.h>
#include <classes/requester.h>
#include <gadgets/layout.h>
#include <gadgets/string.h>
#include <gadgets/chooser.h>
#include <gadgets/button.h>
#include <images/label.h>
#include <clib/alib_protos.h>
#include <proto/exec.h>
#include <proto/intuition.h>
#include <proto/chooser.h>
#include <proto/layout.h>
#include <proto/window.h>
#include <proto/button.h>
#include <proto/string.h>
#include <proto/label.h>
#include <proto/requester.h>

#include "platform.h"
#include "reaction_internal.h"

/* The seam's dialogs under ReAction. A message and a choice are one
   requester.class requester -- an EasyRequest by another name, which is
   what an Amiga program asks a question with. A form is a window.class
   window: a layout.gadget column of label.image labels beside
   string.gadget and chooser.gadget fields, then OK and Cancel. Each
   class is reached by its *_GetClass(), not its name: not every
   ReAction class makes its name public (3.2's do not all). The
   application's window is blocked under each (an empty Intuition
   Requester, and the busy pointer from Intuition V39), as MUI puts its
   window to sleep, so nothing typed lands in the document behind. */

struct Library *WindowBase = NULL;
struct Library *LayoutBase = NULL;
struct Library *ButtonBase = NULL;
struct Library *StringBase = NULL;
struct Library *ChooserBase = NULL;
struct Library *LabelBase = NULL;
struct Library *RequesterBase = NULL;

/* By path, as ReAction programs open them: 3.5 and later assign
   SYS:Classes into LIBS:. V44 is 3.5's. requester.class is the one that
   may be missing (3.1.4 has none), and EasyRequest stands in for it. */
static const struct {
    const char *name;
    struct Library **base;
    wp_bool needed;
} k_classes[] = {
    { "window.class",          &WindowBase,    WP_TRUE  },
    { "gadgets/layout.gadget", &LayoutBase,    WP_TRUE  },
    { "gadgets/button.gadget", &ButtonBase,    WP_TRUE  },
    { "gadgets/string.gadget", &StringBase,    WP_TRUE  },
    { "gadgets/chooser.gadget",&ChooserBase,   WP_TRUE  },
    { "images/label.image",    &LabelBase,     WP_TRUE  },
    { "requester.class",       &RequesterBase, WP_FALSE }
};
#define RA_CLASS_COUNT (sizeof(k_classes) / sizeof(k_classes[0]))
#define RA_MIN_VERSION 44

static const char *g_missing = NULL;
static struct Window *g_win = NULL;
static const char *g_app = NULL;

wp_bool reaction_open(void)
{
    u32 i;

    g_missing = NULL;
    for (i = 0; i < RA_CLASS_COUNT; i++) {
        if (*k_classes[i].base != NULL) continue;
        *k_classes[i].base = OpenLibrary((CONST_STRPTR)k_classes[i].name, RA_MIN_VERSION);
        if (*k_classes[i].base == NULL && k_classes[i].needed) {
            g_missing = k_classes[i].name;
            reaction_close();
            g_missing = k_classes[i].name;
            return WP_FALSE;
        }
    }
    return WP_TRUE;
}

void reaction_close(void)
{
    u32 i;

    for (i = RA_CLASS_COUNT; i > 0; i--) {
        if (*k_classes[i - 1].base != NULL) CloseLibrary(*k_classes[i - 1].base);
        *k_classes[i - 1].base = NULL;
    }
}

const char *reaction_missing(void)
{
    return g_missing;
}

void reaction_set_window(struct Window *win, const char *app_name)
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

/* EasyRequest's gadget string is a format too, and it shows '_' as it is:
   '%' doubled, '_' (requester.class's shortcut mark) dropped. */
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

LONG reaction_request(const char *title, const char *gadgets, const char *body)
{
    LONG r = 0;

    if (title == NULL) title = g_app;
    block_window();
    if (RequesterBase != NULL) {
        Object *req;
        ULONG args[1];

        args[0] = (ULONG)body;
        /* V47 (3.2) formats the body with RawDoFmt when it is given
           REQ_VarArgs, so the text goes in as the argument to a "%s" and
           a '%' in it is shown. Before V47 there is no REQ_VarArgs. */
        if (RequesterBase->lib_Version >= 47) {
            req = NewObject(REQUESTER_GetClass(), NULL,
                            REQ_Type, REQTYPE_INFO,
                            REQ_TitleText, (ULONG)title,
                            REQ_BodyText, (ULONG)"%s",
                            REQ_VarArgs, (ULONG)args,
                            REQ_GadgetText, (ULONG)gadgets,
                            TAG_DONE);
        } else {
            req = NewObject(REQUESTER_GetClass(), NULL,
                            REQ_Type, REQTYPE_INFO,
                            REQ_TitleText, (ULONG)title,
                            REQ_BodyText, (ULONG)body,
                            REQ_GadgetText, (ULONG)gadgets,
                            TAG_DONE);
        }
        if (req != NULL) {
            struct orRequest msg;
            struct Screen *locked = NULL;

            /* Until V47 a requester with no window needs a screen. */
            if (g_win == NULL) locked = LockPubScreen(NULL);
            msg.MethodID = RM_OPENREQ;
            msg.or_Attrs = NULL;
            msg.or_Window = g_win;
            msg.or_Screen = g_win != NULL ? NULL : locked;
            r = (LONG)DoMethodA(req, (Msg)&msg);
            if (locked != NULL) UnlockPubScreen(NULL, locked);
            DisposeObject(req);
            unblock_window();
            return r;
        }
    }
    {
        struct EasyStruct es;
        char g[256];
        ULONG args[1];

        easy_gadgets(gadgets, g, (u32)sizeof(g));
        args[0] = (ULONG)body;
        es.es_StructSize = sizeof(es);
        es.es_Flags = 0;
        es.es_Title = (UBYTE *)title;
        es.es_TextFormat = (UBYTE *)"%s";
        es.es_GadgetFormat = (UBYTE *)g;
        r = EasyRequestArgs(g_win, &es, NULL, args);
    }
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
    gadgets = kind == PLAT_DIALOG_YESNO ? "_Yes|_No"
            : kind == PLAT_DIALOG_OKCANCEL ? "_OK|_Cancel" : "_OK";
    r = reaction_request(NULL, gadgets, body);
    if (out != NULL) {
        if (kind == PLAT_DIALOG_YESNO) *out = r == 1 ? PLAT_DR_YES : PLAT_DR_NO;
        else if (kind == PLAT_DIALOG_OKCANCEL) *out = r == 1 ? PLAT_DR_OK : PLAT_DR_CANCEL;
        else *out = PLAT_DR_OK;
    }
    return WP_OK;
}

/* ---- plat_dialog_choice ------------------------------------------- */

/* A gadget an option. The requester numbers them 1, 2, ... from the left
   and gives the rightmost 0, its cancel answer, so a choice has a Cancel
   of its own on the right, or its last option could never be picked --
   the caller's own "Cancel" (platform.h's rule) where it gives one. The
   question is the body, under the program's name, as an Amiga requester
   has it. */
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
    r = reaction_request(NULL, gadgets, body);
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
#define RA_ID_OK      1
#define RA_ID_CANCEL  2
#define RA_ID_FIELD   10
#define RA_KEY_ESC    0x45
#define RA_CODE_TAB   0x09
#define RA_CODE_HELP  0x5F

static void free_labels(struct List *l)
{
    struct Node *n;

    while ((n = RemHead(l)) != NULL) FreeChooserNode(n);
}

wp_status plat_dialog_form(plat_window *parent,
                            const u8 *title_utf8, u32 title_len,
                            plat_form_field *fields, u32 count,
                            wp_bool *out_cancelled)
{
    static char title[80];
    struct List labels[PLAT_FORM_MAX_FIELDS];
    Object *gadget[PLAT_FORM_MAX_FIELDS];
    Object *label[PLAT_FORM_MAX_FIELDS];
    struct TagItem tags[2 * PLAT_FORM_MAX_FIELDS + 8];
    Object *ok = NULL, *cancel = NULL, *buttons = NULL, *column = NULL, *wobj = NULL;
    struct Window *win;
    wp_status st = WP_OK;
    int done = 0;              /* 1 OK, -1 Cancel */
    u32 i, k, t;
    ULONG sig = 0;

    WP_UNUSED(parent);
    if (fields == NULL || count == 0 || count > PLAT_FORM_MAX_FIELDS) return WP_RANGE;
    if (WindowBase == NULL) return WP_UNSUPPORTED;    /* reaction_open() not called */
    to_native(title_utf8, title_len, title, (u32)sizeof(title));

    for (i = 0; i < count; i++) {
        NewList(&labels[i]);
        gadget[i] = NULL;
        label[i] = NULL;
    }

    for (i = 0; i < count && st == WP_OK; i++) {
        label[i] = NewObject(LABEL_GetClass(), NULL,
                             LABEL_Text, (ULONG)(fields[i].label != NULL ? fields[i].label : ""),
                             TAG_DONE);
        if (fields[i].kind == PLAT_FORM_CHOICE) {
            for (k = 0; k < fields[i].option_count; k++) {
                struct Node *n = AllocChooserNode(CNA_Text, (ULONG)fields[i].options[k], TAG_DONE);
                if (n == NULL) { st = WP_NOMEM; break; }
                AddTail(&labels[i], n);
            }
            gadget[i] = NewObject(CHOOSER_GetClass(), NULL,
                                  GA_ID, (ULONG)(RA_ID_FIELD + i),
                                  GA_RelVerify, TRUE,
                                  CHOOSER_PopUp, TRUE,
                                  CHOOSER_Labels, (ULONG)&labels[i],
                                  CHOOSER_Selected, (ULONG)(fields[i].index < fields[i].option_count ? fields[i].index : 0),
                                  TAG_DONE);
        } else {
            gadget[i] = NewObject(STRING_GetClass(), NULL,
                                  GA_ID, (ULONG)(RA_ID_FIELD + i),
                                  GA_RelVerify, TRUE,
                                  GA_TabCycle, TRUE,
                                  STRINGA_MaxChars, (ULONG)(PLAT_FORM_TEXT_MAX + 1),
                                  STRINGA_TextVal, (ULONG)(fields[i].text != NULL ? fields[i].text : ""),
                                  TAG_DONE);
        }
        if (label[i] == NULL || gadget[i] == NULL) st = WP_NOMEM;
    }
    if (st == WP_OK) {
        ok = NewObject(BUTTON_GetClass(), NULL,
                       GA_ID, RA_ID_OK, GA_RelVerify, TRUE, GA_Text, (ULONG)"_OK", TAG_DONE);
        cancel = NewObject(BUTTON_GetClass(), NULL,
                           GA_ID, RA_ID_CANCEL, GA_RelVerify, TRUE, GA_Text, (ULONG)"_Cancel", TAG_DONE);
        if (ok != NULL && cancel != NULL) {
            buttons = NewObject(LAYOUT_GetClass(), NULL,
                                LAYOUT_Orientation, LAYOUT_ORIENT_HORIZ,
                                LAYOUT_EvenSize, TRUE,
                                LAYOUT_AddChild, (ULONG)ok,
                                LAYOUT_AddChild, (ULONG)cancel,
                                TAG_DONE);
        }
        if (buttons == NULL) st = WP_NOMEM;
    }
    if (st != WP_OK) {
        /* Nothing is owned by a layout yet but the buttons, if their row
           was made. */
        if (buttons != NULL) DisposeObject(buttons);
        else {
            if (ok != NULL) DisposeObject(ok);
            if (cancel != NULL) DisposeObject(cancel);
        }
        for (i = 0; i < count; i++) {
            if (gadget[i] != NULL) DisposeObject(gadget[i]);
            if (label[i] != NULL) DisposeObject(label[i]);
            free_labels(&labels[i]);
        }
        return st;
    }

    /* The column: each field with its label, then the buttons, which keep
       their own height. The layout owns all of it from here. */
    t = 0;
    tags[t].ti_Tag = LAYOUT_Orientation; tags[t++].ti_Data = LAYOUT_ORIENT_VERT;
    tags[t].ti_Tag = LAYOUT_SpaceOuter;  tags[t++].ti_Data = TRUE;
    tags[t].ti_Tag = LAYOUT_DeferLayout; tags[t++].ti_Data = TRUE;
    for (i = 0; i < count; i++) {
        tags[t].ti_Tag = LAYOUT_AddChild; tags[t++].ti_Data = (ULONG)gadget[i];
        tags[t].ti_Tag = CHILD_Label;     tags[t++].ti_Data = (ULONG)label[i];
    }
    tags[t].ti_Tag = LAYOUT_AddChild;      tags[t++].ti_Data = (ULONG)buttons;
    tags[t].ti_Tag = CHILD_WeightedHeight; tags[t++].ti_Data = 0;
    tags[t].ti_Tag = TAG_DONE;             tags[t].ti_Data = 0;
    column = NewObjectA(LAYOUT_GetClass(), NULL, tags);
    if (column == NULL) {
        DisposeObject(buttons);
        for (i = 0; i < count; i++) {
            DisposeObject(gadget[i]);
            DisposeObject(label[i]);
            free_labels(&labels[i]);
        }
        return WP_NOMEM;
    }

    wobj = NewObject(WINDOW_GetClass(), NULL,
                     WA_Title, (ULONG)title,
                     WA_Activate, TRUE,
                     WA_DragBar, TRUE,
                     WA_CloseGadget, TRUE,
                     WA_DepthGadget, TRUE,
                     WA_IDCMP, IDCMP_GADGETUP | IDCMP_RAWKEY | IDCMP_CLOSEWINDOW,
                     g_win != NULL ? WA_CustomScreen : TAG_IGNORE, (ULONG)(g_win != NULL ? g_win->WScreen : NULL),
                     g_win != NULL ? WINDOW_RefWindow : TAG_IGNORE, (ULONG)g_win,
                     WINDOW_Position, g_win != NULL ? WPOS_CENTERWINDOW : WPOS_CENTERSCREEN,
                     WINDOW_Layout, (ULONG)column,
                     TAG_DONE);
    if (wobj == NULL) {
        DisposeObject(column);
        for (i = 0; i < count; i++) free_labels(&labels[i]);
        return WP_NOMEM;
    }

    block_window();
    win = (struct Window *)DoMethod(wobj, WM_OPEN, NULL);
    if (win == NULL) {
        st = WP_NOMEM;
        done = -1;
    } else {
        for (i = 0; i < count; i++) {
            if (fields[i].kind != PLAT_FORM_CHOICE) {
                ActivateLayoutGadget((struct Gadget *)column, win, NULL, (ULONG)gadget[i]);
                break;
            }
        }
        GetAttr(WINDOW_SigMask, wobj, &sig);
    }

    while (!done) {
        ULONG res;
        UWORD code = 0;

        Wait(sig);
        while ((res = DoMethod(wobj, WM_HANDLEINPUT, &code)) != WMHI_LASTMSG) {
            switch (res & WMHI_CLASSMASK) {
            case WMHI_CLOSEWINDOW:
                done = -1;
                break;
            case WMHI_RAWKEY:
                if ((code & 0x7F) == RA_KEY_ESC) done = -1;
                break;
            case WMHI_GADGETUP:
                k = (u32)(res & WMHI_GADGETMASK);
                if (k == RA_ID_OK) done = 1;
                else if (k == RA_ID_CANCEL) done = -1;
                else if (k >= RA_ID_FIELD && k < RA_ID_FIELD + count
                         && fields[k - RA_ID_FIELD].kind != PLAT_FORM_CHOICE
                         && code != RA_CODE_TAB && code != RA_CODE_HELP) {
                    done = 1;            /* Return in a text field is OK */
                }
                break;
            default:
                break;
            }
        }
    }

    if (done == 1) {
        for (i = 0; i < count; i++) {
            ULONG v = 0;
            if (fields[i].kind == PLAT_FORM_CHOICE) {
                GetAttr(CHOOSER_Selected, gadget[i], &v);
                if ((u32)v < fields[i].option_count) fields[i].index = (u32)v;
            } else if (fields[i].text != NULL && fields[i].text_cap > 0) {
                const char *s;
                u32 n;
                GetAttr(STRINGA_TextVal, gadget[i], &v);
                s = (const char *)v;
                if (s == NULL) s = "";
                n = (u32)strlen(s);
                if (n > PLAT_FORM_TEXT_MAX) n = PLAT_FORM_TEXT_MAX;
                if (n > fields[i].text_cap - 1) n = fields[i].text_cap - 1;
                memcpy(fields[i].text, s, n);
                fields[i].text[n] = '\0';
            }
        }
    }

    if (win != NULL) DoMethod(wobj, WM_CLOSE, NULL);
    DisposeObject(wobj);                 /* the column, its gadgets and labels */
    for (i = 0; i < count; i++) free_labels(&labels[i]);
    unblock_window();
    if (out_cancelled != NULL) *out_cancelled = (wp_bool)(done != 1);
    return st;
}
