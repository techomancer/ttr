/*
 * tx/scrollbar.cpp - wide scroll bars with SGI's look (tx/scrollbar.h,
 * tx/DESIGN.md).
 *
 * Away from IRIX, Motif's XmScrollBar class keeps its resources, its
 * callbacks and its keys; its drawing, the slider's size and place, and
 * what the mouse does are done here. The class's expose, resize,
 * set_values, initialize and destroy are wrapped, once, so that every
 * scroll bar, including those XmList, XmText and XmScrolledWindow make,
 * is one of these; each gets translations of its own for the buttons.
 *
 * The slider is never shorter than twice the bar is thick (Motif's can
 * shrink to 9 pixels), so its place and the value are worked out here,
 * after Motif has worked out its own. Motif keeps the slider's picture
 * in a pixmap the size of the trough; it is painted here. The callbacks
 * go out as Motif's do (ScrollCallback in Motif's ScrollBar.c): the
 * reason's own list, or valueChanged when that list is empty.
 */
#include "scrollbar.h"

#include "core/scale.h"

#include <stdio.h>
#include <string.h>
#include <X11/Xresource.h>
#include <Xm/Xm.h>
#include <Xm/Scale.h>

#if !defined(__sgi)
#include <X11/IntrinsicP.h>
#include <X11/CoreP.h>
#include <Xm/DrawP.h>
#include <Xm/PrimitiveP.h>
#include <Xm/ScrollBarP.h>
#endif

using ttr::scaled;
using ttr::scaled_line;

namespace tx {

#if !defined(__sgi)

namespace {

enum Part { PART_NONE, PART_ARROW1, PART_ARROW2, PART_SLIDER, PART_TROUGH };

/* What a scroll bar has beyond Motif's record, kept under its widget
 * (an XContext). */
struct Sb {
    int hover;              /* Part under the pointer */
    GC gc;                  /* any colour */
    Pixel light;            /* the background lit up */
    Pixel light_of;         /* the background 'light' was made from */
    bool have_light;
    XtIntervalId timer;     /* the redraw after Motif's */
    /* A button held down. */
    int pressed;            /* the Part it went down on; PART_NONE: none */
    bool dragging;
    int grab;               /* where in the slider it was taken, in pixels */
    int px, py;             /* the pointer */
    XtIntervalId repeat;    /* an arrow or the trough, held */
};

XContext g_context = 0;
XtExposeProc g_expose = 0;
XtWidgetProc g_resize = 0;
XtSetValuesFunc g_set_values = 0;
XtInitProc g_initialize = 0;
XtWidgetProc g_destroy = 0;

Sb* sb_of(Widget w)
{
    XPointer p = 0;
    if (XFindContext(XtDisplay(w), (XID)(unsigned long)w, g_context, &p) != 0)
        return 0;
    return (Sb*)p;
}

bool inverse(XmScrollBarWidget sb)
{
    return sb->scrollBar.processing_direction == XmMAX_ON_TOP ||
           sb->scrollBar.processing_direction == XmMAX_ON_LEFT;
}

/* Thermometers, flat sliders, XmScale's bar and turned-round bars (rare)
 * stay Motif's. */
bool ours(XmScrollBarWidget sb)
{
    Widget parent = XtParent((Widget)sb);
    return sb->scrollBar.sliding_mode != XmTHERMOMETER &&
           sb->scrollBar.etched_slider == XmSHADOWED_BACKGROUND && !inverse(sb) &&
           !(parent && XmIsScale(parent));
}

bool vertical(XmScrollBarWidget sb)
{
    return sb->scrollBar.orientation == XmVERTICAL;
}

/* The trough along the bar: where it starts, and its length. */
void trough(XmScrollBarWidget sb, int* start, int* len)
{
    *start = vertical(sb) ? sb->scrollBar.slider_area_y : sb->scrollBar.slider_area_x;
    *len = vertical(sb) ? sb->scrollBar.slider_area_height : sb->scrollBar.slider_area_width;
}

/* The slider's length: its share of the trough, but at least twice the
 * bar's thickness (half the trough at most). */
int slider_length(XmScrollBarWidget sb)
{
    int start, len;
    trough(sb, &start, &len);
    int across = vertical(sb) ? sb->scrollBar.slider_area_width : sb->scrollBar.slider_area_height;
    long range = (long)sb->scrollBar.maximum - sb->scrollBar.minimum;
    int share = range > 0 ? (int)(((double)len * sb->scrollBar.slider_size) / range + 0.5) : len;
    int least = 2 * across;
    if (least > len / 2)
        least = len / 2;
    if (share < least)
        share = least;
    if (share > len)
        share = len;
    if (share < 1)
        share = 1;
    return share;
}

/* How far the slider can travel, and the values it covers. */
int travel(XmScrollBarWidget sb)
{
    int start, len;
    trough(sb, &start, &len);
    return len - slider_length(sb);
}

long span(XmScrollBarWidget sb)
{
    return (long)sb->scrollBar.maximum - sb->scrollBar.minimum - sb->scrollBar.slider_size;
}

/* The slider's place and size for the value, in Motif's fields. */
void place_slider(XmScrollBarWidget sb)
{
    if (!ours(sb))
        return;
    int start, len;
    trough(sb, &start, &len);
    int l = slider_length(sb), t = len - l;
    long sp = span(sb);
    int at = start;
    if (sp > 0 && t > 0)
        at += (int)(((double)(sb->scrollBar.value - sb->scrollBar.minimum) * t) / sp + 0.5);
    if (vertical(sb)) {
        sb->scrollBar.slider_x = sb->scrollBar.slider_area_x;
        sb->scrollBar.slider_width = sb->scrollBar.slider_area_width;
        sb->scrollBar.slider_y = (short)at;
        sb->scrollBar.slider_height = (short)l;
    } else {
        sb->scrollBar.slider_y = sb->scrollBar.slider_area_y;
        sb->scrollBar.slider_height = sb->scrollBar.slider_area_height;
        sb->scrollBar.slider_x = (short)at;
        sb->scrollBar.slider_width = (short)l;
    }
}

/* The value for the slider starting at pixel 'at' along the bar. */
int value_at(XmScrollBarWidget sb, int at)
{
    int start, len;
    trough(sb, &start, &len);
    int t = travel(sb);
    long sp = span(sb);
    long v = sb->scrollBar.minimum;
    if (t > 0 && sp > 0)
        v += (long)(((double)(at - start) * sp) / t + (at >= start ? 0.5 : -0.5));
    if (v < sb->scrollBar.minimum)
        v = sb->scrollBar.minimum;
    if (v > sb->scrollBar.minimum + (sp > 0 ? sp : 0))
        v = sb->scrollBar.minimum + (sp > 0 ? sp : 0);
    return (int)v;
}

/* The background halfway to white: the lit slider and arrows. */
Pixel light_pixel(XmScrollBarWidget sb, Sb* s)
{
    Pixel bg = sb->core.background_pixel;
    if (s->have_light && s->light_of == bg)
        return s->light;
    Display* dpy = XtDisplay((Widget)sb);
    Colormap cmap = sb->core.colormap;
    if (s->have_light && s->light != s->light_of)
        XFreeColors(dpy, cmap, &s->light, 1, 0);
    XColor c;
    c.pixel = bg;
    XQueryColor(dpy, cmap, &c);
    c.red = (unsigned short)(c.red + (65535 - c.red) / 2);
    c.green = (unsigned short)(c.green + (65535 - c.green) / 2);
    c.blue = (unsigned short)(c.blue + (65535 - c.blue) / 2);
    c.flags = DoRed | DoGreen | DoBlue;
    /* A full colour map: the slider is not lit. */
    s->light = XAllocColor(dpy, cmap, &c) ? c.pixel : bg;
    s->light_of = bg;
    s->have_light = true;
    return s->light;
}

/* Our own GC: Motif's are shared (XtAllocateGC), and another widget's
 * clipping can be left in them. */
GC gc_of(XmScrollBarWidget sb, Sb* s, Drawable d)
{
    if (!s->gc) {
        XGCValues v;
        v.graphics_exposures = False;
        s->gc = XCreateGC(XtDisplay((Widget)sb), d, GCGraphicsExposures, &v);
    }
    return s->gc;
}

void fill(Display* dpy, Drawable d, GC gc, Pixel p, int x, int y, int w, int h)
{
    if (w <= 0 || h <= 0)
        return;
    XSetForeground(dpy, gc, p);
    XFillRectangle(dpy, d, gc, x, y, (unsigned)w, (unsigned)h);
}

/* The slider into Motif's pixmap: a dark line at each end, a raised
 * face, lit under the pointer or while dragged, and its grip across the
 * middle (sliderMark: three grooves, one, a dot, or none). */
void paint_slider(XmScrollBarWidget sb, Sb* s)
{
    Drawable pm = sb->scrollBar.pixmap;
    int w = sb->scrollBar.slider_width, h = sb->scrollBar.slider_height;
    if (!pm || w <= 0 || h <= 0 || !ours(sb))
        return;
    Display* dpy = XtDisplay((Widget)sb);
    GC gc = gc_of(sb, s, pm);
    bool lit = s->hover == PART_SLIDER || s->dragging;
    bool vertical = sb->scrollBar.orientation == XmVERTICAL;
    Pixel face = lit ? light_pixel(sb, s) : sb->core.background_pixel;
    Pixel dark = sb->primitive.bottom_shadow_color;
    fill(dpy, pm, gc, face, 0, 0, w, h);
    int st = sb->primitive.shadow_thickness;
    int line = scaled_line(1);
    /* The ends, then the bevel between them. */
    int len = vertical ? h : w, across = vertical ? w : h;
    if (len > 2 * line + 2 * st) {
        if (vertical) {
            fill(dpy, pm, gc, dark, 0, 0, w, line);
            fill(dpy, pm, gc, dark, 0, h - line, w, line);
            XmeDrawShadows(dpy, pm, sb->primitive.top_shadow_GC, sb->primitive.bottom_shadow_GC,
                           0, line, w, h - 2 * line, st, XmSHADOW_OUT);
        } else {
            fill(dpy, pm, gc, dark, 0, 0, line, h);
            fill(dpy, pm, gc, dark, w - line, 0, line, h);
            XmeDrawShadows(dpy, pm, sb->primitive.top_shadow_GC, sb->primitive.bottom_shadow_GC,
                           line, 0, w - 2 * line, h, st, XmSHADOW_OUT);
        }
    } else {
        XmeDrawShadows(dpy, pm, sb->primitive.top_shadow_GC, sb->primitive.bottom_shadow_GC,
                       0, 0, w, h, st, XmSHADOW_OUT);
    }
    unsigned char mark = sb->scrollBar.slider_mark;
    if (mark == XmROUND_MARK) {
        int r = scaled(3);
        if (len >= 2 * r + 2 * st + 4 && across >= 2 * r + 2 * st)
            XmeDrawCircle(dpy, pm, sb->primitive.top_shadow_GC, sb->primitive.bottom_shadow_GC, 0,
                          w / 2 - r, h / 2 - r, (Dimension)(2 * r), (Dimension)(2 * r),
                          (Dimension)st, 0);
        return;
    }
    int grooves = mark == XmTHUMB_MARK ? 3 : mark == XmETCHED_LINE ? 1 : 0;
    if (!grooves)
        return;
    /* A groove is a dark line over a light one; between grooves, a gap. */
    int gap = scaled(2) > line ? scaled(2) : line + 1;
    int pitch = 2 * line + gap;
    int total = grooves * pitch - gap;
    if (len < total + 2 * st + 2 * line + scaled(4))
        return;
    int margin = st + scaled(2);
    int from = margin, to = across - margin;
    if (to - from < scaled(4))
        return;
    int start = len / 2 - total / 2;
    for (int i = 0; i < grooves; i++) {
        int p = start + i * pitch;
        if (vertical) {
            fill(dpy, pm, gc, dark, from, p, to - from, line);
            fill(dpy, pm, gc, sb->primitive.top_shadow_color, from, p + line, to - from, line);
        } else {
            fill(dpy, pm, gc, dark, p, from, line, to - from);
            fill(dpy, pm, gc, sb->primitive.top_shadow_color, p + line, from, line, to - from);
        }
    }
}

void copy_slider(XmScrollBarWidget sb, Sb* s)
{
    Widget w = (Widget)sb;
    if (!XtIsRealized(w) || !sb->scrollBar.pixmap || sb->scrollBar.slider_width <= 0 ||
        sb->scrollBar.slider_height <= 0)
        return;
    XCopyArea(XtDisplay(w), sb->scrollBar.pixmap, XtWindow(w), gc_of(sb, s, XtWindow(w)), 0, 0,
              (unsigned)sb->scrollBar.slider_width, (unsigned)sb->scrollBar.slider_height,
              sb->scrollBar.slider_x, sb->scrollBar.slider_y);
}

/* An arrow: a raised button (sunken while pressed) with a solid
 * triangle, lit under the pointer, dimmed where it cannot go further. */
void paint_arrow(XmScrollBarWidget sb, Sb* s, int which)
{
    Widget wd = (Widget)sb;
    Display* dpy = XtDisplay(wd);
    Window win = XtWindow(wd);
    int x = which == 1 ? sb->scrollBar.arrow1_x : sb->scrollBar.arrow2_x;
    int y = which == 1 ? sb->scrollBar.arrow1_y : sb->scrollBar.arrow2_y;
    int w = sb->scrollBar.arrow_width, h = sb->scrollBar.arrow_height;
    if (w <= 0 || h <= 0)
        return;
    unsigned char dir = which == 1 ? sb->scrollBar.arrow1_orientation
                                   : sb->scrollBar.arrow2_orientation;
    bool pressed = which == 1 ? sb->scrollBar.arrow1_selected : sb->scrollBar.arrow2_selected;
    /* Arrow 1 goes towards the minimum, unless the direction is turned. */
    bool towards_min = (which == 1) != inverse(sb);
    bool at_end = towards_min ? sb->scrollBar.value <= sb->scrollBar.minimum
                              : sb->scrollBar.value >=
                                    sb->scrollBar.maximum - sb->scrollBar.slider_size;
    bool lit = !at_end && (s->hover == (which == 1 ? PART_ARROW1 : PART_ARROW2) || pressed);
    GC gc = gc_of(sb, s, win);
    fill(dpy, win, gc, lit ? light_pixel(sb, s) : sb->core.background_pixel, x, y, w, h);
    int st = sb->primitive.shadow_thickness;
    XmeDrawShadows(dpy, win, sb->primitive.top_shadow_GC, sb->primitive.bottom_shadow_GC, x, y,
                   (Dimension)w, (Dimension)h, (Dimension)st,
                   pressed ? XmSHADOW_IN : XmSHADOW_OUT);
    /* The triangle: its base two thirds of the inside, as SGI's, its
     * height half its base. */
    int inside = (w < h ? w : h) - 2 * st;
    int base = inside * 2 / 3;
    if (base < 3)
        base = 3;
    base |= 1;              /* odd: a point in the middle */
    int half = base / 2;
    int depth = half + 1;
    int cx = x + w / 2, cy = y + h / 2;
    if (pressed) {
        cx += scaled_line(1);
        cy += scaled_line(1);
    }
    XPoint p[3];
    switch (dir) {
    case XmARROW_UP:
        p[0].x = (short)cx; p[0].y = (short)(cy - depth / 2 - 1);
        p[1].x = (short)(cx - half - 1); p[1].y = (short)(cy - depth / 2 + depth);
        p[2].x = (short)(cx + half + 1); p[2].y = p[1].y;
        break;
    case XmARROW_DOWN:
        p[0].x = (short)cx; p[0].y = (short)(cy + depth / 2 + 1);
        p[1].x = (short)(cx - half); p[1].y = (short)(cy + depth / 2 - depth);
        p[2].x = (short)(cx + half + 1); p[2].y = p[1].y;
        break;
    case XmARROW_LEFT:
        p[0].x = (short)(cx - depth / 2 - 1); p[0].y = (short)cy;
        p[1].x = (short)(cx - depth / 2 + depth); p[1].y = (short)(cy - half - 1);
        p[2].x = p[1].x; p[2].y = (short)(cy + half + 1);
        break;
    default:
        p[0].x = (short)(cx + depth / 2 + 1); p[0].y = (short)cy;
        p[1].x = (short)(cx + depth / 2 - depth); p[1].y = (short)(cy - half);
        p[2].x = p[1].x; p[2].y = (short)(cy + half + 1);
        break;
    }
    XSetForeground(dpy, gc, at_end ? sb->primitive.bottom_shadow_color : sb->primitive.foreground);
    XFillPolygon(dpy, win, gc, p, 3, Convex, CoordModeOrigin);
}

void paint_arrows(XmScrollBarWidget sb, Sb* s)
{
    if (!XtIsRealized((Widget)sb) || !sb->scrollBar.show_arrows)
        return;
    paint_arrow(sb, s, 1);
    paint_arrow(sb, s, 2);
}

/* Greyed out, as Motif does it. */
void paint_insensitive(XmScrollBarWidget sb)
{
    Widget w = (Widget)sb;
    if (XtIsSensitive(w))
        return;
    int m = sb->primitive.highlight_thickness + sb->primitive.shadow_thickness;
    XSetClipMask(XtDisplay(w), sb->scrollBar.unavailable_GC, None);
    if ((int)XtWidth(w) > 2 * m && (int)XtHeight(w) > 2 * m)
        XFillRectangle(XtDisplay(w), XtWindow(w), sb->scrollBar.unavailable_GC, m, m,
                       XtWidth(w) - 2 * m, XtHeight(w) - 2 * m);
}

/* The slider where the value puts it, and the arrows. */
void redraw(XmScrollBarWidget sb, Sb* s)
{
    if (!ours(sb))
        return;
    place_slider(sb);
    paint_slider(sb, s);
    Widget w = (Widget)sb;
    if (!XtIsRealized(w))
        return;
    if (sb->scrollBar.slider_area_width > 0 && sb->scrollBar.slider_area_height > 0)
        XClearArea(XtDisplay(w), XtWindow(w), sb->scrollBar.slider_area_x,
                   sb->scrollBar.slider_area_y, (unsigned)sb->scrollBar.slider_area_width,
                   (unsigned)sb->scrollBar.slider_area_height, False);
    copy_slider(sb, s);
    paint_arrows(sb, s);
    paint_insensitive(sb);
}

void redraw_soon_cb(XtPointer data, XtIntervalId*)
{
    Widget w = (Widget)data;
    Sb* s = sb_of(w);
    if (!s)
        return;
    s->timer = 0;
    redraw((XmScrollBarWidget)w, s);
}

void redraw_soon(Widget w, Sb* s)
{
    if (!s->timer)
        s->timer = XtAppAddTimeOut(XtWidgetToApplicationContext(w), 0, redraw_soon_cb,
                                   (XtPointer)w);
}

bool inside(int px, int py, int x, int y, int w, int h)
{
    return px >= x && py >= y && px < x + w && py < y + h;
}

int part_at(XmScrollBarWidget sb, int x, int y)
{
    if (sb->scrollBar.show_arrows) {
        if (inside(x, y, sb->scrollBar.arrow1_x, sb->scrollBar.arrow1_y,
                   sb->scrollBar.arrow_width, sb->scrollBar.arrow_height))
            return PART_ARROW1;
        if (inside(x, y, sb->scrollBar.arrow2_x, sb->scrollBar.arrow2_y,
                   sb->scrollBar.arrow_width, sb->scrollBar.arrow_height))
            return PART_ARROW2;
    }
    if (inside(x, y, sb->scrollBar.slider_x, sb->scrollBar.slider_y, sb->scrollBar.slider_width,
               sb->scrollBar.slider_height))
        return PART_SLIDER;
    return PART_TROUGH;
}

/* The pointer: what it is over lights up. A press or release is drawn
 * again after Motif has drawn its own arrow. */
void pointer_eh(Widget w, XtPointer, XEvent* ev, Boolean*)
{
    Sb* s = sb_of(w);
    XmScrollBarWidget sb = (XmScrollBarWidget)w;
    if (!s || !ours(sb))
        return;
    int part = s->hover;
    switch (ev->type) {
    case EnterNotify:
        part = part_at(sb, ev->xcrossing.x, ev->xcrossing.y);
        break;
    case LeaveNotify:
        part = PART_NONE;
        break;
    case MotionNotify:
        part = part_at(sb, ev->xmotion.x, ev->xmotion.y);
        break;
    case ButtonPress:
    case ButtonRelease:
        part = part_at(sb, ev->xbutton.x, ev->xbutton.y);
        break;
    case KeyPress:
        /* Motif's keys move Motif's slider: put ours back. */
        redraw_soon(w, s);
        break;
    }
    if (part != s->hover) {
        s->hover = part;
        redraw_soon(w, s);
    }
}

/* ---- the buttons ---- */

/* A new value: the slider moves, and the callbacks hear of it as Motif
 * would tell them (ScrollCallback in Motif's ScrollBar.c). */
void callback(XmScrollBarWidget sb, int reason, XEvent* ev, int pixel)
{
    XmScrollBarCallbackStruct cb;
    cb.reason = reason;
    cb.event = ev;
    cb.value = sb->scrollBar.value;
    cb.pixel = pixel;
    XtCallbackList list = 0;
    switch (reason) {
    case XmCR_INCREMENT: list = sb->scrollBar.increment_callback; break;
    case XmCR_DECREMENT: list = sb->scrollBar.decrement_callback; break;
    case XmCR_PAGE_INCREMENT: list = sb->scrollBar.page_increment_callback; break;
    case XmCR_PAGE_DECREMENT: list = sb->scrollBar.page_decrement_callback; break;
    case XmCR_TO_TOP: list = sb->scrollBar.to_top_callback; break;
    case XmCR_TO_BOTTOM: list = sb->scrollBar.to_bottom_callback; break;
    case XmCR_DRAG:
        if (sb->scrollBar.drag_callback)
            XtCallCallbackList((Widget)sb, sb->scrollBar.drag_callback, &cb);
        return;
    default: break;
    }
    if (list) {
        XtCallCallbackList((Widget)sb, list, &cb);
        return;
    }
    cb.reason = XmCR_VALUE_CHANGED;
    XtCallCallbackList((Widget)sb, sb->scrollBar.value_changed_callback, &cb);
}

int clamp_value(XmScrollBarWidget sb, long v)
{
    long hi = (long)sb->scrollBar.maximum - sb->scrollBar.slider_size;
    if (v > hi)
        v = hi;
    if (v < sb->scrollBar.minimum)
        v = sb->scrollBar.minimum;
    return (int)v;
}

/* False when the value stays. */
bool move_to(XmScrollBarWidget sb, Sb* s, long v, int reason, XEvent* ev)
{
    int nv = clamp_value(sb, v);
    if (nv == sb->scrollBar.value)
        return false;
    sb->scrollBar.value = nv;
    redraw(sb, s);
    callback(sb, reason, ev, vertical(sb) ? s->py : s->px);
    return true;
}

int pointer_along(XmScrollBarWidget sb, Sb* s)
{
    return vertical(sb) ? s->py : s->px;
}

int slider_start(XmScrollBarWidget sb)
{
    return vertical(sb) ? sb->scrollBar.slider_y : sb->scrollBar.slider_x;
}

int slider_len(XmScrollBarWidget sb)
{
    return vertical(sb) ? sb->scrollBar.slider_height : sb->scrollBar.slider_width;
}

/* One step of what the held button does; false when there is nothing
 * more to do. */
bool step(XmScrollBarWidget sb, Sb* s, XEvent* ev)
{
    long v = sb->scrollBar.value;
    switch (s->pressed) {
    case PART_ARROW1:
        return move_to(sb, s, v - sb->scrollBar.increment, XmCR_DECREMENT, ev);
    case PART_ARROW2:
        return move_to(sb, s, v + sb->scrollBar.increment, XmCR_INCREMENT, ev);
    case PART_TROUGH: {
        /* Page towards the pointer, until the slider is under it. */
        int p = pointer_along(sb, s);
        if (p < slider_start(sb))
            return move_to(sb, s, v - sb->scrollBar.page_increment, XmCR_PAGE_DECREMENT, ev);
        if (p >= slider_start(sb) + slider_len(sb))
            return move_to(sb, s, v + sb->scrollBar.page_increment, XmCR_PAGE_INCREMENT, ev);
        return false;
    }
    }
    return false;
}

void repeat_cb(XtPointer data, XtIntervalId*)
{
    Widget w = (Widget)data;
    Sb* s = sb_of(w);
    if (!s)
        return;
    s->repeat = 0;
    XmScrollBarWidget sb = (XmScrollBarWidget)w;
    /* An arrow repeats while the pointer stays on it. */
    if (s->pressed != PART_TROUGH && part_at(sb, s->px, s->py) != s->pressed)
        return;
    if (step(sb, s, 0))
        s->repeat = XtAppAddTimeOut(XtWidgetToApplicationContext(w),
                                    (unsigned long)sb->scrollBar.repeat_delay, repeat_cb, data);
}

void set_arrow(XmScrollBarWidget sb, int part, bool down)
{
    if (part == PART_ARROW1)
        sb->scrollBar.arrow1_selected = down;
    else if (part == PART_ARROW2)
        sb->scrollBar.arrow2_selected = down;
}

/* Button 1: an arrow steps, the trough pages, the slider is dragged;
 * with Ctrl, to the start or the end. Button 2 puts the slider's middle
 * under the pointer and drags it. */
void press_action(Widget w, XEvent* ev, String*, Cardinal*)
{
    Sb* s = sb_of(w);
    XmScrollBarWidget sb = (XmScrollBarWidget)w;
    if (!s || !ours(sb) || ev->type != ButtonPress)
        return;
    s->px = ev->xbutton.x;
    s->py = ev->xbutton.y;
    unsigned b = ev->xbutton.button;
    int part = part_at(sb, s->px, s->py);
    if (s->pressed != PART_NONE)
        return;
    if (b == 1 && (ev->xbutton.state & ControlMask)) {
        bool up = part == PART_ARROW1 ||
                  (part == PART_TROUGH && pointer_along(sb, s) < slider_start(sb));
        if (up)
            move_to(sb, s, sb->scrollBar.minimum, XmCR_TO_TOP, ev);
        else
            move_to(sb, s, sb->scrollBar.maximum, XmCR_TO_BOTTOM, ev);
        return;
    }
    if (b == 2 && part != PART_ARROW1 && part != PART_ARROW2) {
        s->pressed = PART_SLIDER;
        s->dragging = true;
        s->grab = slider_len(sb) / 2;
        move_to(sb, s, value_at(sb, pointer_along(sb, s) - s->grab), XmCR_DRAG, ev);
        redraw(sb, s);
        return;
    }
    if (b != 1)
        return;
    s->pressed = part;
    if (part == PART_SLIDER) {
        s->dragging = true;
        s->grab = pointer_along(sb, s) - slider_start(sb);
        redraw(sb, s);
        return;
    }
    set_arrow(sb, part, true);
    redraw(sb, s);
    if (step(sb, s, ev))
        s->repeat = XtAppAddTimeOut(XtWidgetToApplicationContext(w),
                                    (unsigned long)sb->scrollBar.initial_delay, repeat_cb,
                                    (XtPointer)w);
}

/* The wheel (buttons 4 and 5, "up" or "down"): three steps, as Motif's
 * own binding has it; a page with Shift, Ctrl or Alt held. */
void wheel_action(Widget w, XEvent* ev, String* params, Cardinal* nparams)
{
    Sb* s = sb_of(w);
    XmScrollBarWidget sb = (XmScrollBarWidget)w;
    if (!s || !ours(sb) || !nparams || *nparams < 1)
        return;
    bool up = strcmp(params[0], "up") == 0;
    unsigned mods = ev && (ev->type == ButtonPress || ev->type == ButtonRelease)
                        ? ev->xbutton.state & (ShiftMask | ControlMask | Mod1Mask)
                        : 0;
    if (mods) {
        long d = sb->scrollBar.page_increment;
        move_to(sb, s, sb->scrollBar.value + (up ? -d : d),
                up ? XmCR_PAGE_DECREMENT : XmCR_PAGE_INCREMENT, ev);
        return;
    }
    long d = 3L * sb->scrollBar.increment;
    move_to(sb, s, sb->scrollBar.value + (up ? -d : d), up ? XmCR_DECREMENT : XmCR_INCREMENT, ev);
}

void motion_action(Widget w, XEvent* ev, String*, Cardinal*)
{
    Sb* s = sb_of(w);
    XmScrollBarWidget sb = (XmScrollBarWidget)w;
    if (!s || ev->type != MotionNotify)
        return;
    s->px = ev->xmotion.x;
    s->py = ev->xmotion.y;
    if (s->dragging)
        move_to(sb, s, value_at(sb, pointer_along(sb, s) - s->grab), XmCR_DRAG, ev);
}

void release_action(Widget w, XEvent* ev, String*, Cardinal*)
{
    Sb* s = sb_of(w);
    XmScrollBarWidget sb = (XmScrollBarWidget)w;
    if (!s || s->pressed == PART_NONE)
        return;
    if (s->repeat) {
        XtRemoveTimeOut(s->repeat);
        s->repeat = 0;
    }
    bool dragged = s->dragging;
    set_arrow(sb, s->pressed, false);
    s->pressed = PART_NONE;
    s->dragging = false;
    if (ev->type == ButtonRelease) {
        s->px = ev->xbutton.x;
        s->py = ev->xbutton.y;
        s->hover = part_at(sb, s->px, s->py);
    }
    redraw(sb, s);
    /* The end of a drag: the value it ends at, as Motif tells it. */
    if (dragged)
        callback(sb, XmCR_VALUE_CHANGED, ev, pointer_along(sb, s));
}

XtTranslations buttons(XtAppContext app)
{
    static XtAppContext registered = 0;
    static XtTranslations table = 0;
    if (registered != app) {
        static XtActionsRec actions[] = {
            { (String)"TtrScrollPress", press_action },
            { (String)"TtrScrollMotion", motion_action },
            { (String)"TtrScrollRelease", release_action },
            { (String)"TtrScrollWheel", wheel_action },
        };
        XtAppAddActions(app, actions, XtNumber(actions));
        registered = app;
    }
    if (!table)
        table = XtParseTranslationTable(
            "<Btn1Down>: TtrScrollPress()\n"
            "<Btn2Down>: TtrScrollPress()\n"
            /* Motif binds the wheel as press-and-release sequences:
             * the same sequences, so that they take Motif's place. */
            "~s ~c ~m ~a <Btn4Down>,<Btn4Up>: TtrScrollWheel(up)\n"
            "~s ~c ~m ~a <Btn5Down>,<Btn5Up>: TtrScrollWheel(down)\n"
            "<Btn4Down>,<Btn4Up>: TtrScrollWheel(up)\n"
            "<Btn5Down>,<Btn5Up>: TtrScrollWheel(down)\n"
            "<Btn1Motion>: TtrScrollMotion()\n"
            "<Btn2Motion>: TtrScrollMotion()\n"
            "<Btn1Up>: TtrScrollRelease()\n"
            "<Btn2Up>: TtrScrollRelease()");
    return table;
}

void expose_m(Widget w, XEvent* ev, Region region)
{
    XmScrollBarWidget sb = (XmScrollBarWidget)w;
    Sb* s = sb_of(w);
    if (!s || !ours(sb)) {
        g_expose(w, ev, region);
        return;
    }
    if (sb->primitive.shadow_thickness > 0)
        XmeDrawShadows(XtDisplay(w), XtWindow(w), sb->primitive.bottom_shadow_GC,
                       sb->primitive.top_shadow_GC, sb->primitive.highlight_thickness,
                       sb->primitive.highlight_thickness,
                       XtWidth(w) - 2 * sb->primitive.highlight_thickness,
                       XtHeight(w) - 2 * sb->primitive.highlight_thickness,
                       sb->primitive.shadow_thickness, XmSHADOW_OUT);
    copy_slider(sb, s);
    paint_arrows(sb, s);
    paint_insensitive(sb);
    /* Primitive's expose draws the focus highlight. */
    xmPrimitiveClassRec.core_class.expose(w, ev, region);
}

void resize_m(Widget w)
{
    g_resize(w);
    Sb* s = sb_of(w);
    if (s) {
        place_slider((XmScrollBarWidget)w);
        paint_slider((XmScrollBarWidget)w, s);
    }
}

Boolean set_values_m(Widget cur, Widget req, Widget nw, ArgList args, Cardinal* n)
{
    Boolean again = g_set_values(cur, req, nw, args, n);
    Sb* s = sb_of(nw);
    if (s) {
        XmScrollBarWidget sb = (XmScrollBarWidget)nw;
        /* Motif may have put its own slider and arrows in the window. */
        if (!again)
            redraw(sb, s);
        else {
            place_slider(sb);
            paint_slider(sb, s);
        }
    }
    return again;
}

void initialize_m(Widget req, Widget nw, ArgList args, Cardinal* n)
{
    g_initialize(req, nw, args, n);
    Sb* s = (Sb*)XtMalloc(sizeof(Sb));
    memset(s, 0, sizeof(*s));
    XSaveContext(XtDisplay(nw), (XID)(unsigned long)nw, g_context, (XPointer)s);
    XtAddEventHandler(nw,
                      EnterWindowMask | LeaveWindowMask | PointerMotionMask | ButtonPressMask |
                          ButtonReleaseMask | KeyPressMask,
                      False, pointer_eh, 0);
    if (ours((XmScrollBarWidget)nw))
        XtOverrideTranslations(nw, buttons(XtWidgetToApplicationContext(nw)));
    place_slider((XmScrollBarWidget)nw);
    paint_slider((XmScrollBarWidget)nw, s);
}

void destroy_m(Widget w)
{
    Sb* s = sb_of(w);
    if (s) {
        Display* dpy = XtDisplay(w);
        if (s->timer)
            XtRemoveTimeOut(s->timer);
        if (s->repeat)
            XtRemoveTimeOut(s->repeat);
        if (s->gc)
            XFreeGC(dpy, s->gc);
        if (s->have_light && s->light != s->light_of)
            XFreeColors(dpy, w->core.colormap, &s->light, 1, 0);
        XDeleteContext(dpy, (XID)(unsigned long)w, g_context);
        XtFree((char*)s);
    }
    g_destroy(w);
}

} /* namespace */

void sgi_scroll_bar_look()
{
    if (g_context)
        return;
    g_context = XUniqueContext();
    XtInitializeWidgetClass(xmScrollBarWidgetClass);
    CoreClassPart& c = xmScrollBarClassRec.core_class;
    g_expose = c.expose;
    g_resize = c.resize;
    g_set_values = c.set_values;
    g_initialize = c.initialize;
    g_destroy = c.destroy;
    c.expose = expose_m;
    c.resize = resize_m;
    c.set_values = set_values_m;
    c.initialize = initialize_m;
    c.destroy = destroy_m;
}

#else /* __sgi */

void sgi_scroll_bar_look()
{
}

#endif

void setup_scroll_bars(Display* dpy)
{
    XrmDatabase low = 0;
    char w[16];
    sprintf(w, "%d", scaled(k_scroll_bar_width));
    XrmPutStringResource(&low, "*XmScrollBar.width", w);
    XrmPutStringResource(&low, "*XmScrollBar.height", w);
    XrmPutStringResource(&low, "*XmScale.scaleHeight", w);
#if defined(__sgi)
    /* IRIS IM's own scroll bars, in every program, not only in ttr. */
    XrmPutStringResource(&low, "*sgiMode", "True");
    XrmPutStringResource(&low, "*useEnhancedSGILook", "True");
#elif defined(XmNsliderMark)
    XrmPutStringResource(&low, "*XmScrollBar.sliderMark", "THUMB_MARK");
#endif
    XrmDatabase db = XtDatabase(dpy);
    XrmCombineDatabase(low, &db, False);
    sgi_scroll_bar_look();
}

} /* namespace tx */
