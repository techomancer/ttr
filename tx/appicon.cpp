/*
 * tx/appicon.cpp - a program's icon on its window (tx/appicon.h).
 */
#include "appicon.h"
#include "pixmap.h"

#include "core/port.h"
#include "x11/svg.h"

#include <X11/Xatom.h>
#include <X11/Xutil.h>
#include <Xm/Xm.h>

#include <stdlib.h>
#include <string.h>

namespace tx {

namespace {

const int k_sizes[] = { 16, 32, 48 };
const int k_nsizes = 3;
const int k_pixmap_size = 48;

/* The icon pixmap and its mask, for window managers without
 * _NET_WM_ICON. */
void set_pixmap(Widget shell, const uint32_t* argb, int size)
{
    Display* dpy = XtDisplay(shell);
    Screen* scr = XtScreen(shell);
    Visual* vis = DefaultVisualOfScreen(scr);
    int depth = DefaultDepthOfScreen(scr);
    Window root = RootWindowOfScreen(scr);

    XImage* img = XCreateImage(dpy, vis, (unsigned)depth, ZPixmap, 0, 0, (unsigned)size,
                               (unsigned)size, 32, 0);
    if (!img)
        return;
    img->data = (char*)malloc((size_t)img->bytes_per_line * size);
    if (!img->data) {
        XDestroyImage(img);
        return;
    }
    int bpl = (size + 7) / 8;
    char* bits = (char*)calloc((size_t)bpl * size, 1);
    int x, y;
    for (y = 0; y < size; y++) {
        for (x = 0; x < size; x++) {
            uint32_t p = argb[y * size + x];
            bool opaque = (p >> 24) >= 0x80;
            XPutPixel(img, x, y,
                      opaque ? rgb_pixel(dpy, scr, p & 0xffffff) : 0);
            if (opaque && bits)
                bits[y * bpl + x / 8] |= (char)(1 << (x % 8));
        }
    }
    Pixmap pm = XCreatePixmap(dpy, root, (unsigned)size, (unsigned)size, (unsigned)depth);
    GC gc = XCreateGC(dpy, pm, 0, 0);
    XPutImage(dpy, pm, gc, img, 0, 0, 0, 0, (unsigned)size, (unsigned)size);
    XFreeGC(dpy, gc);
    XDestroyImage(img);
    Pixmap mask = None;
    if (bits) {
        mask = XCreateBitmapFromData(dpy, root, bits, (unsigned)size, (unsigned)size);
        free(bits);
    }
    XtVaSetValues(shell, XmNiconPixmap, pm, XmNiconMask, mask, (char*)0);
}

} /* namespace */

void set_app_icon(Widget shell, const char* svg)
{
    if (!XtIsRealized(shell))
        return;
    /* _NET_WM_ICON: width, height and the pixels for each size; format
     * 32 is a long per item whatever its size. */
    int total = 0, i;
    for (i = 0; i < k_nsizes; i++)
        total += 2 + k_sizes[i] * k_sizes[i];
    long* prop = new long[total];
    uint32_t* argb = new uint32_t[k_pixmap_size * k_pixmap_size];
    int n = 0;
    bool any = false;
    for (i = 0; i < k_nsizes; i++) {
        int s = k_sizes[i];
        if (!ttr::svg_render_text(svg, s, argb))
            continue;
        any = true;
        prop[n++] = s;
        prop[n++] = s;
        for (int j = 0; j < s * s; j++)
            prop[n++] = (long)argb[j];
        if (s == k_pixmap_size)
            set_pixmap(shell, argb, s);
    }
    if (any) {
        Display* dpy = XtDisplay(shell);
        XChangeProperty(dpy, XtWindow(shell), XInternAtom(dpy, "_NET_WM_ICON", False),
                        XA_CARDINAL, 32, PropModeReplace, (unsigned char*)prop, n);
    }
    delete [] argb;
    delete [] prop;
}

} /* namespace tx */
