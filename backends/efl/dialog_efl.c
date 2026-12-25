/* SPDX-License-Identifier: LGPL-2.1-or-later */
#include <stdlib.h>
#include <string.h>
#include <Ecore_Input.h>
#include <Ecore_File.h>
#include "efl_internal.h"

/* The seam's dialogs, each a window of its own that stays above the
   application's. Return presses the button with the focus, which begins
   on the default one; Escape and the window's close button cancel. */

static Evas_Object *g_win = NULL;
static int g_depth = 0;

static void (*g_while_waiting)(void) = NULL;

void efl_init(Evas_Object *win, void (*while_waiting)(void))
{
    g_win = win;
    g_while_waiting = while_waiting;
}

Evas_Object *efl_window(void) { return g_win; }
wp_bool efl_modal(void) { return (wp_bool)(g_depth > 0); }

void efl_wait(const int *done)
{
    g_depth++;
    while (!*done) {
        (void)ecore_main_loop_iterate_may_block(1);
        if (g_while_waiting != NULL) g_while_waiting();
    }
    g_depth--;
}

char *efl_markup(const u8 *utf8, u32 len)
{
    char *plain = (char *)malloc((size_t)len + 1), *m;

    if (plain == NULL) return NULL;
    if (len > 0) memcpy(plain, utf8, len);
    plain[len] = '\0';
    m = elm_entry_utf8_to_markup(plain);
    free(plain);
    return m;
}

static void set_text(Evas_Object *o, const u8 *utf8, u32 len)
{
    char *m = efl_markup(utf8, len);
    if (m != NULL) elm_object_text_set(o, m);
    free(m);
}

/* ---- One dialog up at a time --------------------------------------------- */
#define ANSWER_NONE (-1)
static int g_done;
static int g_answer;

static void answer(int n)
{
    if (g_done) return;
    g_answer = n;
    g_done = 1;
}

static void button_cb(void *data, Evas_Object *o, void *ev)
{
    WP_UNUSED(o); WP_UNUSED(ev);
    answer((int)(long)data);
}

static void close_cb(void *data, Evas_Object *o, void *ev)
{
    WP_UNUSED(data); WP_UNUSED(o); WP_UNUSED(ev);
    answer(ANSWER_NONE);
}

static Eina_Bool escape_cb(void *data, int type, void *event)
{
    const Ecore_Event_Key *k = (const Ecore_Event_Key *)event;
    WP_UNUSED(data); WP_UNUSED(type);
    if (strcmp(k->key, "Escape") == 0) answer(ANSWER_NONE);
    return ECORE_CALLBACK_PASS_ON;
}

/* Not elm_win_modal_set: in EFL 1.29 that disables the items on the main
   window's menu bar for good. The application ignores its own window
   while a dialog is up instead (efl_modal). */
static Evas_Object *new_window(const char *title)
{
    Evas_Object *w = elm_win_add(g_win, "dialog", ELM_WIN_DIALOG_BASIC), *bg;

    elm_win_title_set(w, title);
    evas_object_smart_callback_add(w, "delete,request", close_cb, NULL);
    bg = elm_bg_add(w);
    evas_object_size_hint_weight_set(bg, EVAS_HINT_EXPAND, EVAS_HINT_EXPAND);
    elm_win_resize_object_add(w, bg);
    evas_object_show(bg);
    return w;
}

/* The keyboard goes back to the main window: not every window manager
   sees to it when the pointer has not moved (E13 left neither with it). */
static void end_window(Evas_Object *w)
{
    evas_object_del(w);
    elm_win_activate(g_win);
}

static Evas_Object *new_box(Evas_Object *w, Evas_Object *in, wp_bool across)
{
    Evas_Object *b = elm_box_add(w);

    elm_box_horizontal_set(b, across ? EINA_TRUE : EINA_FALSE);
    if (in != NULL) elm_box_pack_end(in, b);
    evas_object_show(b);
    return b;
}

static void pack(Evas_Object *box, Evas_Object *o, double grow_x, double align_x)
{
    evas_object_size_hint_weight_set(o, grow_x, 0.0);
    evas_object_size_hint_align_set(o, align_x, 0.5);
    evas_object_size_hint_padding_set(o, 6, 6, 4, 4);
    elm_box_pack_end(box, o);
    evas_object_show(o);
}

static Evas_Object *new_button(Evas_Object *w, Evas_Object *box, const u8 *utf8, u32 len, int n)
{
    Evas_Object *b = elm_button_add(w);

    set_text(b, utf8, len);
    evas_object_smart_callback_add(b, "clicked", button_cb, (void *)(long)n);
    pack(box, b, EVAS_HINT_EXPAND, EVAS_HINT_FILL);
    return b;
}

/* Shows the window and waits; the caller reads its fields, then deletes it. */
static int run(Evas_Object *w, Evas_Object *focus)
{
    Ecore_Event_Handler *esc;

    g_done = 0;
    g_answer = ANSWER_NONE;
    esc = ecore_event_handler_add(ECORE_EVENT_KEY_DOWN, escape_cb, NULL);
    evas_object_show(w);
    if (focus != NULL) elm_object_focus_set(focus, EINA_TRUE);
    elm_win_activate(w);
    efl_wait(&g_done);
    ecore_event_handler_del(esc);
    return g_answer;
}

/* ---- A question and its answers ------------------------------------------- */
#define EFL_MAX_CHOICES 24
#define EFL_IN_A_ROW 3u       /* this many answers or fewer stand side by side */

wp_status plat_dialog_choice(plat_window *parent,
                              const u8 *title_utf8, u32 title_len,
                              const u8 * const *option_labels_utf8,
                              const u32 *option_label_lens,
                              u32 option_count, u32 default_index,
                              wp_bool *out_cancelled, u32 *out_index)
{
    static const u8 k_cancel[] = "Cancel";
    Evas_Object *w, *box, *label, *row, *def = NULL, *b;
    wp_bool with_cancel = (wp_bool)(option_count > 1);
    u32 i, cancel_at, longest = 0;
    int hit;

    WP_UNUSED(parent);
    if (g_win == NULL) return WP_UNSUPPORTED;
    if (option_count == 0) return WP_RANGE;
    if (option_count > EFL_MAX_CHOICES) option_count = EFL_MAX_CHOICES;
    cancel_at = option_count;
    for (i = 0; i < option_count; i++) {
        if (option_label_lens[i] > longest) longest = option_label_lens[i];
        if (option_label_lens[i] == 6u && memcmp(option_labels_utf8[i], k_cancel, 6) == 0) {
            cancel_at = i;
            with_cancel = WP_FALSE;
        }
    }

    w = new_window(elm_win_title_get(g_win));
    box = new_box(w, NULL, WP_FALSE);
    elm_win_resize_object_add(w, box);
    label = elm_label_add(w);
    elm_label_line_wrap_set(label, ELM_WRAP_WORD);
    elm_label_wrap_width_set(label, ELM_SCALE_SIZE(340));
    set_text(label, title_utf8, title_len);
    pack(box, label, EVAS_HINT_EXPAND, 0.0);
    row = new_box(w, box, (wp_bool)(option_count + (with_cancel ? 1u : 0u) <= EFL_IN_A_ROW && longest <= 16u));
    evas_object_size_hint_weight_set(row, EVAS_HINT_EXPAND, 0.0);
    evas_object_size_hint_align_set(row, EVAS_HINT_FILL, 0.5);
    for (i = 0; i < option_count; i++) {
        b = new_button(w, row, option_labels_utf8[i], option_label_lens[i], (int)i);
        if (i == default_index || def == NULL) def = b;
    }
    if (with_cancel) (void)new_button(w, row, k_cancel, 6, ANSWER_NONE);

    hit = run(w, def);
    end_window(w);
    if (hit < 0 || (u32)hit == cancel_at) {
        if (out_cancelled) *out_cancelled = WP_TRUE;
        return WP_OK;
    }
    if (out_cancelled) *out_cancelled = WP_FALSE;
    if (out_index) *out_index = (u32)hit;
    return WP_OK;
}

wp_status plat_dialog_message(plat_window *parent, plat_dialog_kind kind,
                               const u8 *utf8_msg, u32 len, plat_dialog_result *out)
{
    static const u8 *const okc[] = { (const u8 *)"OK", (const u8 *)"Cancel" };
    static const u32 okc_len[] = { 2, 6 };
    static const u8 *const yn[] = { (const u8 *)"Yes", (const u8 *)"No", (const u8 *)"Cancel" };
    static const u32 yn_len[] = { 3, 2, 6 };
    wp_bool cancelled = WP_FALSE;
    u32 index = 0;
    wp_status st;

    if (kind == PLAT_DIALOG_YESNO) {
        st = plat_dialog_choice(parent, utf8_msg, len, yn, yn_len, 3, 0, &cancelled, &index);
        if (out) *out = (cancelled || index == 1) ? PLAT_DR_NO : PLAT_DR_YES;
        return st;
    }
    st = plat_dialog_choice(parent, utf8_msg, len, okc, okc_len, kind == PLAT_DIALOG_OKCANCEL ? 2 : 1, 0,
                            &cancelled, &index);
    if (out) *out = (kind == PLAT_DIALOG_OKCANCEL && cancelled) ? PLAT_DR_CANCEL : PLAT_DR_OK;
    return st;
}

/* ---- The form ----------------------------------------------------------------
   A label and a value to a row. A choice is a button showing the one
   picked: a click opens a menu of them all, and the Up and Down keys step
   through them. */
typedef struct {
    const plat_form_field *f;
    u32 index;
    Evas_Object *button, *menu;
} form_choice;

static form_choice g_choice[PLAT_FORM_MAX_FIELDS];

static void choice_show(form_choice *c)
{
    const char *s = c->f->options[c->index];
    set_text(c->button, (const u8 *)s, (u32)strlen(s));
}

static void choice_picked(void *data, Evas_Object *o, void *ev)
{
    form_choice *c = (form_choice *)data;
    WP_UNUSED(o);
    c->index = elm_menu_item_index_get((Elm_Object_Item *)ev);
    choice_show(c);
}

static void choice_open(void *data, Evas_Object *o, void *ev)
{
    form_choice *c = (form_choice *)data;
    int x, y, h;
    WP_UNUSED(ev);
    evas_object_geometry_get(o, &x, &y, NULL, &h);
    elm_menu_move(c->menu, x, y + h);
    evas_object_show(c->menu);
}

static Eina_Bool choice_key(void *data, Evas_Object *o, Evas_Object *src, Evas_Callback_Type type, void *ev)
{
    form_choice *c = (form_choice *)data;
    Evas_Event_Key_Down *k = (Evas_Event_Key_Down *)ev;
    u32 n = c->f->option_count;

    WP_UNUSED(o); WP_UNUSED(src);
    if (type != EVAS_CALLBACK_KEY_DOWN) return EINA_FALSE;
    if (strcmp(k->key, "Down") == 0) c->index = (c->index + 1u) % n;
    else if (strcmp(k->key, "Up") == 0) c->index = (c->index + n - 1u) % n;
    else return EINA_FALSE;
    choice_show(c);
    k->event_flags |= EVAS_EVENT_FLAG_ON_HOLD;
    return EINA_TRUE;
}

wp_status plat_dialog_form(plat_window *parent, const u8 *title_utf8, u32 title_len,
                            plat_form_field *fields, u32 count, wp_bool *out_cancelled)
{
    Evas_Object *w, *box, *table, *row, *values[PLAT_FORM_MAX_FIELDS];
    char title[96];
    u32 i, k;
    int hit;

    WP_UNUSED(parent);
    if (g_win == NULL) return WP_UNSUPPORTED;
    if (count == 0 || count > PLAT_FORM_MAX_FIELDS) return WP_RANGE;

    if (title_len > sizeof title - 1u) title_len = (u32)sizeof title - 1u;
    memcpy(title, title_utf8, title_len);
    title[title_len] = '\0';
    w = new_window(title);
    box = new_box(w, NULL, WP_FALSE);
    elm_win_resize_object_add(w, box);
    table = elm_table_add(w);
    pack(box, table, EVAS_HINT_EXPAND, EVAS_HINT_FILL);

    for (i = 0; i < count; i++) {
        plat_form_field *f = &fields[i];
        Evas_Object *l = elm_label_add(w), *v;

        set_text(l, (const u8 *)f->label, (u32)strlen(f->label));
        evas_object_size_hint_align_set(l, 1.0, 0.5);
        evas_object_size_hint_padding_set(l, 4, 8, 2, 2);
        elm_table_pack(table, l, 0, (int)i, 1, 1);
        evas_object_show(l);
        if (f->kind == PLAT_FORM_CHOICE && f->option_count > 0) {
            form_choice *c = &g_choice[i];

            v = elm_button_add(w);
            c->f = f;
            c->button = v;
            c->index = f->index < f->option_count ? f->index : 0;
            c->menu = elm_menu_add(w);
            for (k = 0; k < f->option_count; k++) {
                char *m = efl_markup((const u8 *)f->options[k], (u32)strlen(f->options[k]));
                (void)elm_menu_item_add(c->menu, NULL, NULL, m, choice_picked, c);
                free(m);
            }
            choice_show(c);
            evas_object_smart_callback_add(v, "clicked", choice_open, c);
            elm_object_event_callback_add(v, choice_key, c);
        } else {
            Elm_Entry_Filter_Limit_Size limit;

            v = elm_entry_add(w);
            elm_entry_single_line_set(v, EINA_TRUE);
            elm_entry_scrollable_set(v, EINA_TRUE);
            elm_entry_cnp_mode_set(v, ELM_CNP_MODE_PLAINTEXT);
            if (f->text != NULL) set_text(v, (const u8 *)f->text, (u32)strlen(f->text));
            limit.max_char_count = 0;
            limit.max_byte_count = f->text_cap > 0 ? (int)f->text_cap - 1 : 0;
            if (limit.max_byte_count > PLAT_FORM_TEXT_MAX) limit.max_byte_count = PLAT_FORM_TEXT_MAX;
            elm_entry_markup_filter_append(v, elm_entry_filter_limit_size, &limit);
            evas_object_smart_callback_add(v, "activated", button_cb, (void *)0L);
        }
        evas_object_size_hint_weight_set(v, EVAS_HINT_EXPAND, 0.0);
        evas_object_size_hint_align_set(v, EVAS_HINT_FILL, 0.5);
        evas_object_size_hint_padding_set(v, 0, 4, 2, 2);
        elm_table_pack(table, v, 1, (int)i, 1, 1);
        evas_object_show(v);
        values[i] = v;
    }
    /* An entry has no width of its own to ask for: this holds the column open. */
    row = evas_object_rectangle_add(evas_object_evas_get(w));
    evas_object_size_hint_min_set(row, ELM_SCALE_SIZE(260), 1);
    elm_table_pack(table, row, 1, (int)count, 1, 1);
    row = new_box(w, box, WP_TRUE);
    evas_object_size_hint_weight_set(row, EVAS_HINT_EXPAND, 0.0);
    evas_object_size_hint_align_set(row, EVAS_HINT_FILL, 0.5);
    (void)new_button(w, row, (const u8 *)"OK", 2, 0);
    (void)new_button(w, row, (const u8 *)"Cancel", 6, ANSWER_NONE);

    hit = run(w, values[0]);
    if (hit >= 0) {
        for (i = 0; i < count; i++) {
            plat_form_field *f = &fields[i];
            if (f->kind == PLAT_FORM_CHOICE && f->option_count > 0) {
                f->index = g_choice[i].index;
            } else if (f->text != NULL && f->text_cap > 0) {
                char *s = elm_entry_markup_to_utf8(elm_object_text_get(values[i]));
                if (s != NULL) {
                    size_t n = strlen(s);
                    if (n > f->text_cap - 1u) n = f->text_cap - 1u;
                    memcpy(f->text, s, n);
                    f->text[n] = '\0';
                }
                free(s);
            }
        }
    }
    end_window(w);
    if (out_cancelled) *out_cancelled = (wp_bool)(hit < 0);
    return WP_OK;
}

/* ---- The file selector ------------------------------------------------------- */
static char g_picked[4096];
static char g_folder[4096];

static void file_cb(void *data, Evas_Object *fs, void *ev)
{
    const char *path = (const char *)ev;

    WP_UNUSED(data);
    if (path == NULL) { answer(ANSWER_NONE); return; }
    if (ecore_file_is_dir(path)) {   /* OK on a folder: into it */
        elm_fileselector_path_set(fs, path);
        return;
    }
    if (path[0] == '\0' || strlen(path) >= sizeof g_picked) return;
    strcpy(g_picked, path);
    answer(0);
}

wp_bool efl_pick_file(const char *title, wp_bool save, const char *dir, const char *name, char *out, u32 cap)
{
    Evas_Object *w, *fs;
    int hit;

    if (g_win == NULL) return WP_FALSE;
    if (dir != NULL && dir[0] != '\0' && strlen(dir) < sizeof g_folder && ecore_file_is_dir(dir)) strcpy(g_folder, dir);
    if (g_folder[0] == '\0' || !ecore_file_is_dir(g_folder)) {
        const char *home = getenv("HOME");
        strcpy(g_folder, home != NULL && strlen(home) < sizeof g_folder ? home : "/");
    }
    w = new_window(title);
    fs = elm_fileselector_add(w);
    elm_fileselector_expandable_set(fs, EINA_FALSE);
    elm_fileselector_is_save_set(fs, save ? EINA_TRUE : EINA_FALSE);
    elm_fileselector_path_set(fs, g_folder);
    if (save && name != NULL && name[0] != '\0') elm_fileselector_current_name_set(fs, name);
    evas_object_size_hint_weight_set(fs, EVAS_HINT_EXPAND, EVAS_HINT_EXPAND);
    evas_object_size_hint_align_set(fs, EVAS_HINT_FILL, EVAS_HINT_FILL);
    elm_win_resize_object_add(w, fs);
    evas_object_show(fs);
    evas_object_smart_callback_add(fs, "done", file_cb, NULL);
    evas_object_smart_callback_add(fs, "activated", file_cb, NULL);
    evas_object_resize(w, ELM_SCALE_SIZE(460), ELM_SCALE_SIZE(420));
    hit = run(w, NULL);
    {
        const char *at = elm_fileselector_path_get(fs);
        if (at != NULL && strlen(at) < sizeof g_folder) strcpy(g_folder, at);
    }
    end_window(w);
    if (hit < 0 || strlen(g_picked) >= cap) return WP_FALSE;
    strcpy(out, g_picked);
    return WP_TRUE;
}
