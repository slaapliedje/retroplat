/* SPDX-License-Identifier: LGPL-2.1-or-later */
#ifndef RP_REACTION_INTERNAL_H
#define RP_REACTION_INTERNAL_H

#include <exec/types.h>
#include <intuition/intuition.h>
#include "types.h"

/* backends/reaction: what an application under ReAction adds to
   backends/amiga -- the seam's dialogs (dialog_reaction.c). Drawing,
   fonts, files and the rest are backends/amiga's, whichever toolkit made
   the window.

   ReAction is the gadget set AmigaOS has shipped since 3.5: 3.5, 3.9,
   3.1.4, 3.2 and OS4. This is written to what 3.5's classes (V44) take,
   and where 3.2 (V47) adds something it is asked for by version.

   The application calls reaction_open() before its first window and
   reaction_close() after its last. Between them this backend owns the
   class libraries below and their bases; an application must not define
   WindowBase, LayoutBase, ChooserBase, ButtonBase, StringBase, LabelBase
   or RequesterBase itself, and may use them while they are open.
   reaction_open() answers WP_FALSE if a class will not open, naming it
   (reaction_missing()), so the application can say which is missing.

   reaction_set_window() names the window dialogs are over and blocked
   under, and the title an Amiga requester carries (the program's name);
   until it is called they open on the Workbench screen with no title. */

wp_bool reaction_open(void);
void reaction_close(void);
const char *reaction_missing(void);
void reaction_set_window(struct Window *win, const char *app_name);

/* The same requester the dialogs use: `body` shown exactly as given (a
   '%' is a '%'), `gadgets` as requester.class and EasyRequest take them
   ("_Save|_Discard|_Cancel"). Gadgets number 1, 2, ... from the left and
   the rightmost is 0, MUI_Request's and EasyRequest's numbering; a lone
   gadget answers 0. The window named above is blocked while it is up.
   Falls back to EasyRequest if requester.class did not open. */
LONG reaction_request(const char *title, const char *gadgets, const char *body);

#endif /* RP_REACTION_INTERNAL_H */
