/* SPDX-License-Identifier: LGPL-2.1-or-later */
#include <string.h>
#include <X11/Intrinsic.h>
#include <X11/StringDefs.h>
#include <Xm/Xm.h>
#include <Xm/DialogS.h>
#include <Xm/Form.h>
#include <Xm/Label.h>
#include <Xm/PushB.h>
#include <Xm/RowColumn.h>
#include <Xm/TextF.h>
#include <Xm/Separator.h>
#include "platform.h"
#include "motif_internal.h"

/* The seam's dialogs as Motif form dialogs, application-modal: the
   question as a label, then the answers as push buttons -- for a choice
   one under another, as the Mac and the ST draw theirs; for a form the
   fields in a column of labels and values, then OK and Cancel. Return
   presses the default button, Escape (osfCancel) the cancel one; the
   window manager's close is Cancel too. */

static Widget g_top = NULL;
static XtAppContext g_app = NULL;

void motif_init(Widget toplevel, XtAppContext app)
{
    g_top = toplevel;
    g_app = app;
}

Widget motif_toplevel(void) { return g_top; }
XtAppContext motif_app(void) { return g_app; }

void motif_modal_loop(const int *done)
{
    XEvent ev;

    while (!*done) {
        XtAppNextEvent(g_app, &ev);
        XtDispatchEvent(&ev);
    }
}

/* A label's lines, broken at spaces near `width` characters: a Motif
   label does not wrap by itself, and the application's messages are a
   sentence or two on one line. */
#define MOTIF_WRAP 52

XmString motif_xmstring(const u8 *utf8, u32 len)
{
    char buf[1024];
    u32 n = 0, unmapped, i, col = 0, last_space = 0;
    XmString s;

    if (len > 0) (void)plat_utf8_to_native(utf8, len, (u8 *)buf, (u32)sizeof(buf) - 1, &n, &unmapped);
    buf[n] = '\0';
    for (i = 0; i < n; i++) {
        if (buf[i] == '\n') { col = 0; last_space = 0; continue; }
        if (buf[i] == ' ') last_space = i;
        if (++col > MOTIF_WRAP && last_space > 0) {
            buf[last_space] = '\n';
            col = i - last_space;
            last_space = 0;
        }
    }
    s = XmStringCreateLtoR(buf, XmSTRING_DEFAULT_CHARSET);
    return s;
}

/* ---- The answer, shared by both dialogs (one is up at a time) --------- */
static int g_done;
static int g_answer;              /* the button's index; -1 cancelled */

static void answer_cb(Widget w, XtPointer client, XtPointer call)
{
    WP_UNUSED(w);
    WP_UNUSED(call);
    if (g_done) return;
    g_answer = (int)(long)client;
    g_done = 1;
}

/* The window manager's close, or the dialog unmapped any other way. */
static void unmap_cb(Widget w, XtPointer client, XtPointer call)
{
    WP_UNUSED(w);
    WP_UNUSED(client);
    WP_UNUSED(call);
    if (g_done) return;
    g_answer = -1;
    g_done = 1;
}

/* The dialog's title bar: the caller's title, or the main window's own
   ("RetroWP - letter.rtf") when it gives none -- a choice's text is its
   question, shown inside. */
static Widget new_dialog(const char *name, const u8 *title_utf8, u32 title_len)
{
    Arg a[6];
    int n = 0;
    Widget form;
    XmString t;

    if (title_len == 0 || title_len > 60) {
        char *own = NULL;
        XtVaGetValues(g_top, XtNtitle, &own, NULL);
        t = motif_xmstring((const u8 *)(own != NULL ? own : ""), own != NULL ? (u32)strlen(own) : 0);
    } else {
        t = motif_xmstring(title_utf8, title_len);
    }

    XtSetArg(a[n], XmNdialogStyle, XmDIALOG_FULL_APPLICATION_MODAL); n++;
    XtSetArg(a[n], XmNautoUnmanage, False); n++;
    XtSetArg(a[n], XmNdialogTitle, t); n++;
    XtSetArg(a[n], XmNhorizontalSpacing, 10); n++;
    XtSetArg(a[n], XmNverticalSpacing, 10); n++;
    XtSetArg(a[n], XmNnoResize, True); n++;
    form = XmCreateFormDialog(g_top, (char *)name, a, (Cardinal)n);
    XmStringFree(t);
    XtAddCallback(form, XmNunmapCallback, unmap_cb, NULL);
    return form;
}

static Widget new_label(Widget parent, const char *name, const u8 *utf8, u32 len)
{
    Arg a[2];
    Widget w;
    XmString s = motif_xmstring(utf8, len);

    XtSetArg(a[0], XmNlabelString, s);
    XtSetArg(a[1], XmNalignment, XmALIGNMENT_BEGINNING);
    w = XmCreateLabel(parent, (char *)name, a, 2);
    XmStringFree(s);
    return w;
}

static Widget new_button(Widget parent, const u8 *utf8, u32 len, int index)
{
    Arg a[1];
    Widget w;
    XmString s = motif_xmstring(utf8, len);

    XtSetArg(a[0], XmNlabelString, s);
    w = XmCreatePushButton(parent, "button", a, 1);
    XmStringFree(s);
    XtAddCallback(w, XmNactivateCallback, answer_cb, (XtPointer)(long)index);
    XtManageChild(w);
    return w;
}

/* Runs the dialog to its answer; the caller reads what it needs and
   takes it down (XtDestroyWidget of its shell, the form's parent).
   `focus` starts with the keyboard: Motif gives it to the first button
   otherwise, and Space presses the focused one -- for "Unsaved changes
   will be lost." that was Discard. (XmNinitialFocus is Motif 1.2's.) */
static int run_dialog(Widget form, Widget focus)
{
    g_done = 0;
    g_answer = -1;
    XtManageChild(form);
    if (focus != NULL) (void)XmProcessTraversal(focus, XmTRAVERSE_CURRENT);
    motif_modal_loop(&g_done);
    XtUnmanageChild(form);
    return g_answer;
}

#define MOTIF_MAX_CHOICES 24

wp_status plat_dialog_choice(plat_window *parent,
                              const u8 *title_utf8, u32 title_len,
                              const u8 * const *option_labels_utf8,
                              const u32 *option_label_lens,
                              u32 option_count, u32 default_index,
                              wp_bool *out_cancelled, u32 *out_index)
{
    static const u8 k_cancel[] = "Cancel";
    Widget form, text, column, def = NULL, cancel = NULL;
    Arg a[8];
    int n, hit;
    u32 i, cancel_at = option_count;   /* the caller's own "Cancel", if any */
    wp_bool with_cancel = (wp_bool)(option_count > 1);

    WP_UNUSED(parent);
    if (g_top == NULL) return WP_UNSUPPORTED;
    if (option_count == 0) return WP_RANGE;
    if (option_count > MOTIF_MAX_CHOICES) option_count = MOTIF_MAX_CHOICES;
    for (i = 0; i < option_count; i++) {
        if (option_label_lens[i] == 6u && memcmp(option_labels_utf8[i], k_cancel, 6) == 0) {
            cancel_at = i;
            with_cancel = WP_FALSE;
            break;
        }
    }

    form = new_dialog("choice", (const u8 *)"", 0);
    text = new_label(form, "message", title_utf8, title_len);
    XtVaSetValues(text, XmNtopAttachment, XmATTACH_FORM, XmNleftAttachment, XmATTACH_FORM,
                  XmNrightAttachment, XmATTACH_FORM, NULL);
    XtManageChild(text);

    n = 0;
    XtSetArg(a[n], XmNorientation, XmVERTICAL); n++;
    XtSetArg(a[n], XmNpacking, XmPACK_COLUMN); n++;
    XtSetArg(a[n], XmNtopAttachment, XmATTACH_WIDGET); n++;
    XtSetArg(a[n], XmNtopWidget, text); n++;
    XtSetArg(a[n], XmNleftAttachment, XmATTACH_FORM); n++;
    XtSetArg(a[n], XmNrightAttachment, XmATTACH_FORM); n++;
    XtSetArg(a[n], XmNbottomAttachment, XmATTACH_FORM); n++;
    column = XmCreateRowColumn(form, "answers", a, (Cardinal)n);
    for (i = 0; i < option_count; i++) {
        Widget b = new_button(column, option_labels_utf8[i], option_label_lens[i], (int)i);
        if (i == default_index) def = b;
        if (i == cancel_at) cancel = b;
    }
    if (with_cancel) cancel = new_button(column, k_cancel, 6, -1);
    XtManageChild(column);
    if (def == NULL && option_count == 1) def = cancel != NULL ? cancel : NULL;
    if (def != NULL) XtVaSetValues(form, XmNdefaultButton, def, NULL);
    if (cancel != NULL) XtVaSetValues(form, XmNcancelButton, cancel, NULL);

    hit = run_dialog(form, def != NULL ? def : cancel);
    XtDestroyWidget(XtParent(form));
    if (hit < 0 || (u32)hit == cancel_at) {
        if (out_cancelled) *out_cancelled = WP_TRUE;
        return WP_OK;
    }
    if (out_cancelled) *out_cancelled = WP_FALSE;
    if (out_index) *out_index = (u32)hit;
    return WP_OK;
}

wp_status plat_dialog_message(plat_window *parent, plat_dialog_kind kind,
                               const u8 *utf8_msg, u32 len,
                               plat_dialog_result *out)
{
    static const u8 *const ok[] = { (const u8 *)"OK" };
    static const u32 ok_len[] = { 2 };
    static const u8 *const okc[] = { (const u8 *)"OK", (const u8 *)"Cancel" };
    static const u32 okc_len[] = { 2, 6 };
    static const u8 *const yn[] = { (const u8 *)"Yes", (const u8 *)"No" };
    static const u32 yn_len[] = { 3, 2 };
    wp_bool cancelled = WP_FALSE;
    u32 index = 0;
    wp_status st;

    switch (kind) {
    case PLAT_DIALOG_OKCANCEL:
        st = plat_dialog_choice(parent, utf8_msg, len, okc, okc_len, 2, 0, &cancelled, &index);
        if (out) *out = cancelled ? PLAT_DR_CANCEL : PLAT_DR_OK;
        break;
    case PLAT_DIALOG_YESNO:
        st = plat_dialog_choice(parent, utf8_msg, len, yn, yn_len, 2, 0, &cancelled, &index);
        if (out) *out = (cancelled || index == 1) ? PLAT_DR_NO : PLAT_DR_YES;
        break;
    default:
        st = plat_dialog_choice(parent, utf8_msg, len, ok, ok_len, 1, 0, &cancelled, &index);
        if (out) *out = PLAT_DR_OK;
        break;
    }
    return st;
}

/* ---- The form ----------------------------------------------------------
   A label and a value per row: a text field, or an option menu (Motif's
   own cycle) for a choice. Return in a field is OK. */
static u32 g_choice_index[PLAT_FORM_MAX_FIELDS];

static void option_cb(Widget w, XtPointer client, XtPointer call)
{
    long v = (long)client;
    WP_UNUSED(w);
    WP_UNUSED(call);
    g_choice_index[v >> 8] = (u32)(v & 0xFF);
}

wp_status plat_dialog_form(plat_window *parent,
                            const u8 *title_utf8, u32 title_len,
                            plat_form_field *fields, u32 count,
                            wp_bool *out_cancelled)
{
    Widget form, grid, buttons, sep, ok, cancel;
    Widget values[PLAT_FORM_MAX_FIELDS];
    Arg a[10];
    int n, hit;
    u32 i, k;

    WP_UNUSED(parent);
    if (g_top == NULL) return WP_UNSUPPORTED;
    if (count == 0 || count > PLAT_FORM_MAX_FIELDS) return WP_RANGE;

    form = new_dialog("form", title_utf8, title_len);
    n = 0;
    XtSetArg(a[n], XmNorientation, XmHORIZONTAL); n++;
    XtSetArg(a[n], XmNpacking, XmPACK_COLUMN); n++;
    XtSetArg(a[n], XmNnumColumns, (short)count); n++;
    XtSetArg(a[n], XmNisAligned, True); n++;
    XtSetArg(a[n], XmNentryAlignment, XmALIGNMENT_END); n++;
    XtSetArg(a[n], XmNtopAttachment, XmATTACH_FORM); n++;
    XtSetArg(a[n], XmNleftAttachment, XmATTACH_FORM); n++;
    XtSetArg(a[n], XmNrightAttachment, XmATTACH_FORM); n++;
    grid = XmCreateRowColumn(form, "fields", a, (Cardinal)n);

    for (i = 0; i < count; i++) {
        plat_form_field *f = &fields[i];
        Widget l = new_label(grid, "label", (const u8 *)f->label, (u32)strlen(f->label));

        XtManageChild(l);
        if (f->kind == PLAT_FORM_CHOICE && f->option_count > 0) {
            Widget pull = XmCreatePulldownMenu(grid, "options", NULL, 0);
            Widget current = NULL;

            g_choice_index[i] = f->index < f->option_count ? f->index : 0;
            for (k = 0; k < f->option_count && k < 255u; k++) {
                XmString s = motif_xmstring((const u8 *)f->options[k], (u32)strlen(f->options[k]));
                Widget b;

                XtSetArg(a[0], XmNlabelString, s);
                b = XmCreatePushButton(pull, "option", a, 1);
                XmStringFree(s);
                XtAddCallback(b, XmNactivateCallback, option_cb, (XtPointer)(long)((i << 8) | k));
                XtManageChild(b);
                if (k == g_choice_index[i]) current = b;
            }
            n = 0;
            XtSetArg(a[n], XmNsubMenuId, pull); n++;
            if (current != NULL) { XtSetArg(a[n], XmNmenuHistory, current); n++; }
            values[i] = XmCreateOptionMenu(grid, "choice", a, (Cardinal)n);
        } else {
            u32 max = f->text_cap > 0 ? f->text_cap - 1u : 0u;
            if (max > PLAT_FORM_TEXT_MAX) max = PLAT_FORM_TEXT_MAX;
            n = 0;
            XtSetArg(a[n], XmNcolumns, (short)(PLAT_FORM_TEXT_MAX < 30 ? PLAT_FORM_TEXT_MAX : 30)); n++;
            XtSetArg(a[n], XmNmaxLength, (int)max); n++;
            XtSetArg(a[n], XmNvalue, f->text != NULL ? f->text : ""); n++;
            values[i] = XmCreateTextField(grid, "text", a, (Cardinal)n);
            XtAddCallback(values[i], XmNactivateCallback, answer_cb, (XtPointer)0);
        }
        XtManageChild(values[i]);
    }
    XtManageChild(grid);

    sep = XmCreateSeparator(form, "sep", NULL, 0);
    XtVaSetValues(sep, XmNtopAttachment, XmATTACH_WIDGET, XmNtopWidget, grid,
                  XmNleftAttachment, XmATTACH_FORM, XmNrightAttachment, XmATTACH_FORM, NULL);
    XtManageChild(sep);

    n = 0;
    XtSetArg(a[n], XmNorientation, XmHORIZONTAL); n++;
    XtSetArg(a[n], XmNpacking, XmPACK_COLUMN); n++;
    XtSetArg(a[n], XmNtopAttachment, XmATTACH_WIDGET); n++;
    XtSetArg(a[n], XmNtopWidget, sep); n++;
    XtSetArg(a[n], XmNrightAttachment, XmATTACH_FORM); n++;
    XtSetArg(a[n], XmNbottomAttachment, XmATTACH_FORM); n++;
    buttons = XmCreateRowColumn(form, "buttons", a, (Cardinal)n);
    ok = new_button(buttons, (const u8 *)"OK", 2, 0);
    cancel = new_button(buttons, (const u8 *)"Cancel", 6, -1);
    XtManageChild(buttons);
    XtVaSetValues(form, XmNdefaultButton, ok, XmNcancelButton, cancel, NULL);

    hit = run_dialog(form, values[0]);
    if (hit < 0) {
        XtDestroyWidget(XtParent(form));
        if (out_cancelled) *out_cancelled = WP_TRUE;
        return WP_OK;
    }
    for (i = 0; i < count; i++) {
        plat_form_field *f = &fields[i];
        if (f->kind == PLAT_FORM_CHOICE && f->option_count > 0) {
            f->index = g_choice_index[i];
        } else if (f->text != NULL && f->text_cap > 0) {
            char *v = XmTextFieldGetString(values[i]);
            if (v != NULL) {
                u32 len = (u32)strlen(v);
                if (len > f->text_cap - 1u) len = f->text_cap - 1u;
                memcpy(f->text, v, len);
                f->text[len] = '\0';
                XtFree(v);
            }
        }
    }
    XtDestroyWidget(XtParent(form));
    if (out_cancelled) *out_cancelled = WP_FALSE;
    return WP_OK;
}
