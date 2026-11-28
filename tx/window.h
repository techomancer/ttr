/*
 * tx/window.h - a program's main window as the window manager sees it:
 * starting maximized, and telling whether it is.
 *
 * Window managers with EWMH (ttr, the modern ones) get _NET_WM_STATE
 * before the window is mapped. mwm and 4Dwm have no maximized state, so
 * there the window asks for the whole screen, frame included, at 0,0.
 */
#ifndef TX_WINDOW_H
#define TX_WINDOW_H

#include <X11/Intrinsic.h>

namespace tx {

/* Does the window manager list this atom in _NET_SUPPORTED? */
bool wm_supports(Display* dpy, const char* atom);

/* Between XtSetMappedWhenManaged(shell, False) + XtRealizeWidget and
 * XtMapWidget: the shell starts maximized. Its size before stays the
 * size to restore to where the window manager keeps one. */
void start_maximized(Widget shell);

/* Is the shell maximized now (both ways)? False under a window manager
 * without EWMH. */
bool is_maximized(Widget shell);

} /* namespace tx */

#endif
