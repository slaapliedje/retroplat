/* SPDX-License-Identifier: LGPL-2.1-or-later */
#ifndef RP_MOTIF_INTERNAL_H
#define RP_MOTIF_INTERNAL_H

#include <X11/Intrinsic.h>
#include "types.h"

/* Private to backends/motif, which is what an application under Motif
   adds to backends/x11: the seam's dialogs (dialog_motif.c) and the
   clipboard (clipboard_motif.c). The application owns the toolkit -- it
   calls XtAppInitialize and builds its own main window -- and hands this
   backend its top-level shell once, before the first dialog.

   Motif 1.1's API and X11R4's, nothing later: that is what Atari System V
   ships, and every Motif since (2.3 on AMIX through amigaux, Open Motif on
   a PC) still takes it. Where 1.1 and 2.x declare a type differently the
   difference is kept here. */

void motif_init(Widget toplevel, XtAppContext app);
Widget motif_toplevel(void);
XtAppContext motif_app(void);

/* Events dispatched until *done is set: how every dialog here is modal.
   The application's own timers and redraws keep running under it. */
void motif_modal_loop(const int *done);

/* An XmString from UTF-8 (ISO-8859-1 on the screen, x11_internal.h): a
   label's text, with '\n' for a new line. The caller frees it. */
#include <Xm/Xm.h>
XmString motif_xmstring(const u8 *utf8, u32 len);

/* XmClipboardCopy's and XmClipboardRetrieve's ids: int in Motif 1.1,
   long from 1.2. */
#if XmVersion >= 1002
typedef long motif_clip_id;
#else
typedef int motif_clip_id;
#endif

#endif /* RP_MOTIF_INTERNAL_H */
