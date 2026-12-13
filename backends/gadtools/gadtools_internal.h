/* SPDX-License-Identifier: LGPL-2.1-or-later */
#ifndef RP_GADTOOLS_INTERNAL_H
#define RP_GADTOOLS_INTERNAL_H

#include <exec/types.h>
#include <intuition/intuition.h>
#include "types.h"

/* backends/gadtools: what an application on plain Intuition and GadTools
   adds to backends/amiga -- the seam's dialogs (dialog_gadtools.c), with
   nothing but what Workbench 2.04 (V37) has in ROM and LIBS:. Drawing,
   fonts, files and the rest are backends/amiga's, whichever toolkit made
   the window.

   A message and a choice are an EasyRequest. A form is a GadTools window:
   a column of STRING_KIND and CYCLE_KIND gadgets with their labels on the
   left, then OK and Cancel, laid out in the screen's font. The
   application's window is blocked under each (an empty Intuition
   Requester, and the busy pointer from Intuition V39).

   The application calls gadtools_open() before its first dialog and
   gadtools_close() after its last. Between them this backend owns
   gadtools.library's base, GadToolsBase; an application must not define
   it itself, and may use it (for its menus, say) while it is open.

   gadtools_set_window() names the window dialogs are over and blocked
   under, and the title an Amiga requester carries (the program's name);
   until it is called they open on the default public screen with no
   title. */

wp_bool gadtools_open(void);
void gadtools_close(void);
void gadtools_set_window(struct Window *win, const char *app_name);

/* The requester the dialogs use: `body` shown exactly as given (a '%' is
   a '%'), `gadgets` as EasyRequest takes them ("Save|Discard|Cancel"; a
   '_' marking a shortcut, as ReAction's requester.class takes, is
   dropped). Gadgets number 1, 2, ... from the left and the rightmost is
   0; a lone gadget answers 0. The window named above is blocked while it
   is up. */
LONG gadtools_request(const char *title, const char *gadgets, const char *body);

#endif /* RP_GADTOOLS_INTERNAL_H */
