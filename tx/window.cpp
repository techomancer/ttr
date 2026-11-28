/*
 * tx/window.cpp - starting maximized (tx/window.h).
 */
#include "window.h"

#include <X11/Xatom.h>
#include <X11/Xutil.h>
#include <Xm/Xm.h>

#include <string.h>

namespace tx {

namespace {

/* The atoms in a window's ATOM list property; 0 when there is none. */
int atom_list(Display* dpy, Window w, Atom prop, Atom* out, int max)
{
    Atom type;
    int format;
    unsigned long count, after;
    unsigned char* data = 0;
    int n = 0;
    if (XGetWindowProperty(dpy, w, prop, 0, 4096, False, XA_ATOM, &type, &format, &count,
                           &after, &data) == Success && data) {
        if (format == 32) {
            Atom* atoms = (Atom*)data;
            for (unsigned long i = 0; i < count && n < max; i++)
                out[n++] = atoms[i];
        }
        XFree(data);
    }
    return n;
}

} /* namespace */

bool wm_supports(Display* dpy, const char* atom)
{
    Atom a = XInternAtom(dpy, atom, False);
    static Atom list[1024];
    int n = atom_list(dpy, DefaultRootWindow(dpy), XInternAtom(dpy, "_NET_SUPPORTED", False),
                      list, 1024);
    for (int i = 0; i < n; i++)
        if (list[i] == a)
            return true;
    return false;
}

void start_maximized(Widget shell)
{
    Display* dpy = XtDisplay(shell);
    if (wm_supports(dpy, "_NET_WM_STATE_MAXIMIZED_VERT")) {
        Atom st[2];
        st[0] = XInternAtom(dpy, "_NET_WM_STATE_MAXIMIZED_VERT", False);
        st[1] = XInternAtom(dpy, "_NET_WM_STATE_MAXIMIZED_HORZ", False);
        XChangeProperty(dpy, XtWindow(shell), XInternAtom(dpy, "_NET_WM_STATE", False), XA_ATOM,
                        32, PropModeReplace, (unsigned char*)st, 2);
        return;
    }
    /* mwm, 4Dwm: the screen less a frame (their borders and title bar
     * are about 6 and 24 pixels), the frame at the corner. */
    Screen* scr = XtScreen(shell);
    int w = WidthOfScreen(scr) - 12, h = HeightOfScreen(scr) - 36;
    XtVaSetValues(shell, XmNx, 0, XmNy, 0, XmNwidth, (Dimension)w, XmNheight, (Dimension)h,
                  (char*)0);
    XSizeHints hints;
    memset(&hints, 0, sizeof(hints));
    long supplied = 0;
    XGetWMNormalHints(dpy, XtWindow(shell), &hints, &supplied);
    hints.flags |= USPosition | USSize;
    hints.x = 0;
    hints.y = 0;
    hints.width = w;
    hints.height = h;
    XSetWMNormalHints(dpy, XtWindow(shell), &hints);
}

bool is_maximized(Widget shell)
{
    if (!XtIsRealized(shell))
        return false;
    Display* dpy = XtDisplay(shell);
    Atom st[32];
    int n = atom_list(dpy, XtWindow(shell), XInternAtom(dpy, "_NET_WM_STATE", False), st, 32);
    Atom v = XInternAtom(dpy, "_NET_WM_STATE_MAXIMIZED_VERT", False);
    Atom h = XInternAtom(dpy, "_NET_WM_STATE_MAXIMIZED_HORZ", False);
    bool vert = false, horz = false;
    for (int i = 0; i < n; i++) {
        if (st[i] == v)
            vert = true;
        if (st[i] == h)
            horz = true;
    }
    return vert && horz;
}

} /* namespace tx */
