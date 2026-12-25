/* SPDX-License-Identifier: LGPL-2.1-or-later */
#ifndef RP_EFL_INTERNAL_H
#define RP_EFL_INTERNAL_H

#include <Elementary.h>
#include "types.h"
#include "platform.h"

/* backends/efl: what an application on the Enlightenment libraries adds
   to backends/ft, which draws its document: the seam's dialogs, a file
   selector and the clipboard. Plain Elementary widgets in their default
   styles, so they wear whatever theme the desktop does.

   The application owns the toolkit: it calls elm_init, builds its own
   window and hands it over once, before the first dialog.

   One rule. A dialog waits for its answer by running the main loop from
   inside the call, so call the seam from the application's own loop,
   never from an EFL callback:

       while (!quit) {
           ecore_main_loop_iterate_may_block(1);
           ... act on what the callbacks noted down ...
       }

   While efl_modal() is true, note nothing down: the click or key was not
   meant for the main window. (GNU C99: EFL's headers need it.) */

/* while_waiting, if given, is called as a dialog waits, once for each
   turn of the main loop: to repaint a window resized under it. */
void efl_init(Evas_Object *win, void (*while_waiting)(void));
Evas_Object *efl_window(void);

/* Runs the main loop until *done is set. */
void efl_wait(const int *done);
wp_bool efl_modal(void);

/* UTF-8 as Elementary's markup: `<` and `&` safe, '\n' a new line. The
   caller frees it (free). */
char *efl_markup(const u8 *utf8, u32 len);

/* The file selector: a name to open, or to save as. dir is the folder to
   start in (NULL: the last one), name the one to offer when saving.
   WP_FALSE when the writer cancels, or the path does not fit. */
wp_bool efl_pick_file(const char *title, wp_bool save, const char *dir, const char *name,
                      char *out, u32 cap);

#endif /* RP_EFL_INTERNAL_H */
