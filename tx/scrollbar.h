/*
 * tx/scrollbar.h - the scroll bars of every ttr program (tx/DESIGN.md):
 * wide enough to hit, and SGI's look. On IRIX that is IRIS IM's own
 * scroll bar (sgiMode, useEnhancedSGILook); elsewhere Motif's XmScrollBar
 * is drawn and lit like it: a raised slider with three grooves, arrows in
 * raised buttons, and the part under the pointer lit up.
 */
#ifndef TX_SCROLLBAR_H
#define TX_SCROLLBAR_H

#include <X11/Intrinsic.h>

namespace tx {

/* A scroll bar's thickness at 100%, in pixels (Motif's is 11, IRIX's 19). */
enum { k_scroll_bar_width = 19 };

/* Before any scroll bar is made: their width at the UI scale (set
 * ttr::set_ui_scale() first), their grip, and their look. The width and
 * grip go in below what X resources say, so a user's own
 * "*XmScrollBar.width" still counts. Every program that shows Motif
 * widgets calls it, through apply_ui_scale (tx/scale.h) or itself. */
void setup_scroll_bars(Display* dpy);

/* The SGI look of Motif's XmScrollBar class, without the sizes (done by
 * setup_scroll_bars). Once per process; nothing on IRIX. */
void sgi_scroll_bar_look();

} /* namespace tx */

#endif
