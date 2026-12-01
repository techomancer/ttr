/* The desktop's wallpaper (wallpaper.h). */
#include "wallpaper.h"

#include "pixels.h"
#include "render.h"

#include "../../tf/vfs.h"
#include "../../ti/ti.h"
#include "../../tw/ximage.h"

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <X11/Xatom.h>

namespace ttrv {

namespace {

const unsigned long k_max_bytes = 256UL << 20;

/* The whole file, malloc'd; 0 with why in err. */
unsigned char* read_file(const char* path, size_t* len, char* err, size_t errlen)
{
    tf::Fs* fs = tf::vfs();
    tf::Stat st;
    int e = fs->stat(path, &st, true);
    if (e) {
        snprintf(err, errlen, "%s", strerror(e));
        return 0;
    }
    tf::Stream* s = fs->open(path, tf::OPEN_READ, 0, &e);
    if (!s) {
        snprintf(err, errlen, "%s", strerror(e));
        return 0;
    }
    size_t cap = st.size ? (size_t)st.size + 1 : 1 << 20;
    unsigned char* d = (unsigned char*)malloc(cap);
    *len = 0;
    while (d) {
        if (*len == cap) {
            unsigned char* n = cap < k_max_bytes ? (unsigned char*)realloc(d, cap * 2) : 0;
            if (!n) {
                free(d);
                d = 0;
                snprintf(err, errlen, "The file is too large.");
                break;
            }
            d = n;
            cap *= 2;
        }
        long got = s->read(d + *len, cap - *len);
        if (got < 0) {
            free(d);
            d = 0;
            snprintf(err, errlen, "%s", strerror((int)-got));
            break;
        }
        if (got == 0)
            break;
        *len += (size_t)got;
    }
    if (!d && !*err)
        snprintf(err, errlen, "Not enough memory.");
    s->close();
    delete s;
    return d;
}

/* The first X error on the wallpaper's connection. */
int g_error = 0, g_request = 0;

int catch_error(Display*, XErrorEvent* e)
{
    if (!g_error) {
        g_error = e->error_code;
        g_request = e->request_code;
    }
    return 0;
}

/* The pixmap a previous setter left on the root by Esetroot's
 * convention, or None. */
Pixmap root_pixmap(Display* dpy, Window root, Atom prop)
{
    Atom type;
    int format;
    unsigned long n, after;
    unsigned char* data = 0;
    Pixmap p = None;
    if (XGetWindowProperty(dpy, root, prop, 0, 1, False, XA_PIXMAP, &type, &format, &n, &after,
                           &data) == Success && data) {
        if (type == XA_PIXMAP && format == 32 && n == 1)
            p = *(Pixmap*)data;
        XFree(data);
    }
    return p;
}

/* The root painter's window (IRIX: bgpaste, or ours) if the property
 * names one that names itself, as xsetroot checks; else None. */
Window root_painter(Display* dpy, Window root, Atom prop)
{
    Atom type;
    int format;
    unsigned long n, after;
    unsigned char* data = 0;
    Window w = None;
    if (XGetWindowProperty(dpy, root, prop, 0, 1, False, XA_WINDOW, &type, &format, &n, &after,
                           &data) == Success && data) {
        if (type == XA_WINDOW && format == 32 && n == 1)
            w = *(Window*)data;
        XFree(data);
    }
    if (w == None)
        return None;
    /* A window that is gone raises an error: caught, and not a painter. */
    int was = g_error;
    data = 0;
    Window self = None;
    if (XGetWindowProperty(dpy, w, prop, 0, 1, False, XA_WINDOW, &type, &format, &n, &after,
                           &data) == Success && data) {
        if (type == XA_WINDOW && format == 32 && n == 1)
            self = *(Window*)data;
        XFree(data);
    }
    XSync(dpy, False);
    g_error = was;
    return self == w ? w : None;
}

/* Free the pixmap the last setter kept (its whole retained client goes,
 * colours included), and take the properties off; on IRIX the root
 * painter too, as xsetroot does. */
void free_old(Display* dpy, Window root)
{
    /* Errors here (a client already gone) are not the new one's. */
    int was = g_error;
    Atom painter = XInternAtom(dpy, "_SGI_ROOTPAINTER_ID", True);
    if (painter != None) {
        Window w = root_painter(dpy, root, painter);
        if (w != None)
            XKillClient(dpy, w);
        XDeleteProperty(dpy, root, painter);
    }
    Atom xroot = XInternAtom(dpy, "_XROOTPMAP_ID", False);
    Atom eset = XInternAtom(dpy, "ESETROOT_PMAP_ID", False);
    Pixmap a = root_pixmap(dpy, root, xroot), b = root_pixmap(dpy, root, eset);
    if (a != None && a == b)
        XKillClient(dpy, a);
    XDeleteProperty(dpy, root, xroot);
    XDeleteProperty(dpy, root, eset);
    XSync(dpy, False);
    g_error = was;
}

} /* namespace */

const char* wall_mode_name(int mode)
{
    return mode == WALL_TILE ? "tile" : "fill";
}

int wall_mode_of(const char* name)
{
    return name && strcmp(name, "tile") == 0 ? WALL_TILE : WALL_FILL;
}

bool set_wallpaper(Display* dpy, const char* path, int mode, bool upright, char* err,
                   size_t errlen)
{
    err[0] = 0;
    int scr = DefaultScreen(dpy);
    int sw = DisplayWidth(dpy, scr), sh = DisplayHeight(dpy, scr);

    size_t len = 0;
    unsigned char* data = read_file(path, &len, err, errlen);
    if (!data)
        return false;
    ti::DecodeOptions o;
    /* Enough pixels to cover the screen at up to 2:1. */
    o.reduce_to = 2 * (sw > sh ? sw : sh);
    o.raw = ti::raw_name(path);
    ti::Image im;
    ti::Info info;
    bool ok = ti::decode(data, len, &im, &info, err, errlen, o);
    ti::Exif exif;
    if (ok && upright) {
        if (o.raw)
            ti::raw_exif(data, len, &exif);     /* libraw turned it already */
        else if (ti::read_exif(data, len, &exif) && exif.orientation >= 2) {
            ti::Image t;
            if (ti::orient(im, exif.orientation, &t))
                im.take(t);
        }
    }
    free(data);
    if (!ok)
        return false;

    /* The picture as the root shows it. */
    ti::Image out;
    if (mode == WALL_TILE) {
        int w = im.w, h = im.h;
        ti::fit(im.w, im.h, sw, sh, 1.0, false, &w, &h);
        if ((w != im.w || h != im.h) && !ti::scale(im, w, h, &out)) {
            snprintf(err, errlen, "Not enough memory to scale the image.");
            return false;
        }
        if (out.empty())
            out.take(im);
    } else {
        double zw = (double)sw / im.w, zh = (double)sh / im.h;
        double z = zw > zh ? zw : zh;
        double x0 = (im.w - sw / z) / 2, y0 = (im.h - sh / z) / 2;
        if (!render_view(im, z, x0, y0, sw, sh, 0x000000, &out)) {
            snprintf(err, errlen, "Not enough memory to scale the image.");
            return false;
        }
    }
    im.clear();

    /* A connection of its own, kept when it closes: the pixmap (and on
     * a colormapped screen its colours) outlive ttrv. */
    Display* d = XOpenDisplay(DisplayString(dpy));
    if (!d) {
        snprintf(err, errlen, "Cannot open the display again.");
        return false;
    }
    g_error = 0;
    XErrorHandler old_handler = XSetErrorHandler(catch_error);
    Window root = RootWindow(d, scr);
    Visual* vis = DefaultVisual(d, scr);
    int depth = DefaultDepth(d, scr);
    PixelFormat fmt;
    tw::ClientImage frame;
    if (!fmt.init(d, vis, DefaultColormap(d, scr), depth) ||
        !frame.create(d, vis, depth, out.w, out.h)) {
        snprintf(err, errlen, "The screen's visual is not one ttrv can draw in.");
        fmt.release();
        XCloseDisplay(d);
        XSetErrorHandler(old_handler);
        return false;
    }
    fmt.convert(out, 0x000000, &frame, 0, 0);
    Pixmap pm = XCreatePixmap(d, root, (unsigned)out.w, (unsigned)out.h, (unsigned)depth);
    GC gc = XCreateGC(d, pm, 0, 0);
    frame.put(pm, gc, 0, 0, 0, 0, out.w, out.h);
    frame.wait();
    frame.destroy();
    XFreeGC(d, gc);

    free_old(d, root);
    Atom xroot = XInternAtom(d, "_XROOTPMAP_ID", False);
    Atom eset = XInternAtom(d, "ESETROOT_PMAP_ID", False);
    XChangeProperty(d, root, xroot, XA_PIXMAP, 32, PropModeReplace, (unsigned char*)&pm, 1);
    XChangeProperty(d, root, eset, XA_PIXMAP, 32, PropModeReplace, (unsigned char*)&pm, 1);
    /* IRIX's desktop (4Dwm's desks, fm's icons on the background in
     * the overlay planes) keeps the root in the desk's colour: pictures
     * there are drawn by a "root painter", a window below all others,
     * as bgpaste makes one. Ours has the pixmap for its background, so
     * the server draws it, and it is named by _SGI_ROOTPAINTER_ID, so
     * the Background panel and xsetroot take it away again. */
    if (XInternAtom(d, "_SGI_DESKS_MANAGER", True) != None) {
        XSetWindowAttributes a;
        a.override_redirect = True;
        a.background_pixmap = pm;
        a.border_pixel = 0;
        a.colormap = DefaultColormap(d, scr);
        Window w = XCreateWindow(d, root, 0, 0, (unsigned)sw, (unsigned)sh, 0, depth,
                                 InputOutput, vis,
                                 CWOverrideRedirect | CWBackPixmap | CWBorderPixel | CWColormap,
                                 &a);
        Atom painter = XInternAtom(d, "_SGI_ROOTPAINTER_ID", False);
        XChangeProperty(d, root, painter, XA_WINDOW, 32, PropModeReplace, (unsigned char*)&w, 1);
        XChangeProperty(d, w, painter, XA_WINDOW, 32, PropModeReplace, (unsigned char*)&w, 1);
        XLowerWindow(d, w);
        XMapWindow(d, w);
    }
    XSetWindowBackgroundPixmap(d, root, pm);
    XClearWindow(d, root);
    XSync(d, False);
    if (g_error) {
        char text[120];
        XGetErrorText(d, g_error, text, sizeof(text));
        snprintf(err, errlen, "The X server refused it (%s, request %d).", text, g_request);
        XCloseDisplay(d);
        XSetErrorHandler(old_handler);
        return false;
    }
    /* The colours stay with the retained client, freed by XKillClient
     * when the next wallpaper comes. */
    fmt.keep();
    XSetCloseDownMode(d, RetainPermanent);
    XCloseDisplay(d);
    XSetErrorHandler(old_handler);
    return true;
}

void clear_wallpaper(Display* dpy)
{
    Window root = DefaultRootWindow(dpy);
    XSync(dpy, False);
    XErrorHandler old_handler = XSetErrorHandler(catch_error);
    free_old(dpy, root);
    XSetErrorHandler(old_handler);
    XSetWindowBackgroundPixmap(dpy, root, None);
    XClearWindow(dpy, root);
    XFlush(dpy);
}

} /* namespace ttrv */
