/*
 * tx/toolbar.cpp - flat buttons with SVG icons (tx/toolbar.h).
 */
#include "toolbar.h"
#include "pixmap.h"

#include "core/port.h"
#include "core/scale.h"
#include "x11/svg.h"

#include <Xm/Xm.h>
#include <Xm/PushB.h>
#include <Xm/RowColumn.h>
#include <Xm/Separator.h>
#include <Xm/ToggleB.h>

#include <string.h>

namespace tx {

int Toolbar::icon_size()
{
    int k = (ttr::ui_scale() + 25) / 100;
    return 16 * (k < 1 ? 1 : k);
}

Toolbar::Toolbar(Widget parent, const char* name, Pressed pressed, void* data)
    : pressed_(pressed), data_(data), hint_(0), hint_data_(0)
{
    box_ = XtVaCreateManagedWidget(name, xmRowColumnWidgetClass, parent,
                                   XmNorientation, XmHORIZONTAL,
                                   XmNpacking, XmPACK_TIGHT,
                                   XmNmarginWidth, ttr::scaled(2),
                                   XmNmarginHeight, ttr::scaled(1),
                                   XmNspacing, 0,
                                   XmNtraversalOn, False, (char*)0);
#ifdef XmNtoolTipEnable
    Widget shell = parent;
    while (shell && !XtIsShell(shell))
        shell = XtParent(shell);
    if (shell)
        XtVaSetValues(shell, XmNtoolTipEnable, True, (char*)0);
#endif
}

Toolbar::~Toolbar()
{
    Display* dpy = XtDisplay(box_);
    for (int i = 0; i < buttons_.size(); i++) {
        if (buttons_[i]->normal)
            XFreePixmap(dpy, buttons_[i]->normal);
        if (buttons_[i]->greyed)
            XFreePixmap(dpy, buttons_[i]->greyed);
        delete buttons_[i];
    }
}

void Toolbar::add(int id, const char* svg, const char* tip, bool toggle)
{
    Button* b = new Button;
    b->bar = this;
    b->id = id;
    b->svg = svg;
    b->tip = tip;
    b->toggle = toggle;
    b->on = false;
    b->inside = false;
    b->normal = b->greyed = None;
    Arg a[12];
    int n = 0;
    XtSetArg(a[n], XmNlabelType, XmPIXMAP); n++;
    XtSetArg(a[n], XmNtraversalOn, False); n++;
    XtSetArg(a[n], XmNhighlightThickness, 0); n++;
    XtSetArg(a[n], XmNshadowThickness, ttr::scaled_line(1)); n++;
    XtSetArg(a[n], XmNmarginWidth, ttr::scaled(3)); n++;
    XtSetArg(a[n], XmNmarginHeight, ttr::scaled(3)); n++;
    if (toggle) {
        XtSetArg(a[n], XmNindicatorOn, False); n++;
        XtSetArg(a[n], XmNfillOnSelect, False); n++;
        b->w = XmCreateToggleButton(box_, (char*)"tool", a, n);
        XtAddCallback(b->w, XmNvalueChangedCallback, activate_cb, (XtPointer)b);
    } else {
        XtSetArg(a[n], XmNdefaultButtonShadowThickness, 0); n++;
        b->w = XmCreatePushButton(box_, (char*)"tool", a, n);
        XtAddCallback(b->w, XmNactivateCallback, activate_cb, (XtPointer)b);
    }
#ifdef XmNtoolTipString
    XmString t = XmStringCreateLocalized((char*)tip);
    XtVaSetValues(b->w, XmNtoolTipString, t, (char*)0);
    XmStringFree(t);
#endif
    XtAddEventHandler(b->w, EnterWindowMask | LeaveWindowMask, False, crossing, (XtPointer)b);
    buttons_.push_back(b);
    draw(b);
    XtManageChild(b->w);
}

void Toolbar::separator()
{
    XtVaCreateManagedWidget("separator", xmSeparatorWidgetClass, box_,
                            XmNorientation, XmVERTICAL,
                            XmNmargin, ttr::scaled(3),
                            XmNwidth, ttr::scaled(8), (char*)0);
}

Toolbar::Button* Toolbar::find(int id)
{
    for (int i = 0; i < buttons_.size(); i++)
        if (buttons_[i]->id == id)
            return buttons_[i];
    return 0;
}

void Toolbar::set_sensitive(int id, bool on)
{
    Button* b = find(id);
    if (!b || (XtIsSensitive(b->w) != False) == on)
        return;
    /* An insensitive widget gets no LeaveNotify. */
    if (!on)
        b->inside = false;
    XtSetSensitive(b->w, on);
    flat(b);
}

void Toolbar::set_on(int id, bool on)
{
    Button* b = find(id);
    if (!b || !b->toggle)
        return;
    b->on = on;
    XmToggleButtonSetState(b->w, on, False);
    flat(b);
}

void Toolbar::set_hint(Hint fn, void* data)
{
    hint_ = fn;
    hint_data_ = data;
}

void Toolbar::recolor()
{
    for (int i = 0; i < buttons_.size(); i++)
        draw(buttons_[i]);
}

/* The icon on the button's colour, and its greyed copy. */
void Toolbar::draw(Button* b)
{
    Display* dpy = XtDisplay(b->w);
    Screen* scr = XtScreen(b->w);
    /* Raised: Motif's shadows for the button's colour. */
    XtVaGetValues(b->w, XmNbackground, &b->bg, (char*)0);
    Pixel fg = 0, sel = 0;
    XmGetColors(scr, DefaultColormapOfScreen(scr), b->bg, &fg, &b->top, &b->bottom, &sel);
    int s = icon_size();
    uint32_t* argb = new uint32_t[s * s];
    uint32_t* rgb = new uint32_t[s * s];
    Pixmap normal = None, greyed = None;
    if (ttr::svg_render_text(b->svg, s, argb)) {
        uint32_t bg = pixel_rgb(dpy, scr, b->bg);
        int br = (int)(bg >> 16) & 0xff, bgr = (int)(bg >> 8) & 0xff, bb = (int)bg & 0xff;
        for (int pass = 0; pass < 2; pass++) {
            for (int i = 0; i < s * s; i++) {
                uint32_t p = argb[i];
                int al = (int)(p >> 24);
                int r = (int)(p >> 16) & 0xff, g = (int)(p >> 8) & 0xff, bl = (int)p & 0xff;
                if (pass == 1) {
                    /* Greyed: the icon's lightness, faded toward the
                     * background. */
                    int l = (r * 3 + g * 6 + bl) / 10;
                    r = (l * 45 + br * 55) / 100;
                    g = (l * 45 + bgr * 55) / 100;
                    bl = (l * 45 + bb * 55) / 100;
                }
                r = (r * al + br * (255 - al)) / 255;
                g = (g * al + bgr * (255 - al)) / 255;
                bl = (bl * al + bb * (255 - al)) / 255;
                rgb[i] = ((uint32_t)r << 16) | ((uint32_t)g << 8) | (uint32_t)bl;
            }
            (pass == 0 ? normal : greyed) = rgb_pixmap(dpy, scr, rgb, s, s);
        }
    }
    delete [] argb;
    delete [] rgb;
    if (normal != None) {
        XtVaSetValues(b->w, XmNlabelPixmap, normal, XmNlabelInsensitivePixmap,
                      greyed != None ? greyed : normal, (char*)0);
        if (b->toggle)
            XtVaSetValues(b->w, XmNselectPixmap, normal, XmNselectInsensitivePixmap,
                          greyed != None ? greyed : normal, (char*)0);
    }
    if (b->normal)
        XFreePixmap(dpy, b->normal);
    if (b->greyed)
        XFreePixmap(dpy, b->greyed);
    b->normal = normal;
    b->greyed = greyed;
    flat(b);
}

/* Flat (the shadows in the button's colour, so nothing moves) unless the
 * pointer is on it or it is a toggle that is on. */
void Toolbar::flat(Button* b)
{
    bool raised = (b->inside && XtIsSensitive(b->w)) || (b->toggle && b->on);
    XtVaSetValues(b->w, XmNtopShadowColor, raised ? b->top : b->bg,
                  XmNbottomShadowColor, raised ? b->bottom : b->bg, (char*)0);
}

void Toolbar::activate_cb(Widget, XtPointer closure, XtPointer)
{
    Button* b = (Button*)closure;
    Toolbar* self = b->bar;
    /* A toggle shows what the program says (set_on), not the click. */
    if (b->toggle)
        XmToggleButtonSetState(b->w, b->on, False);
    if (self->pressed_)
        self->pressed_(self->data_, b->id);
}

void Toolbar::crossing(Widget, XtPointer closure, XEvent* ev, Boolean*)
{
    Button* b = (Button*)closure;
    Toolbar* self = b->bar;
    b->inside = ev->type == EnterNotify;
    self->flat(b);
    if (self->hint_)
        self->hint_(self->hint_data_, b->inside ? b->tip : 0);
}

} /* namespace tx */
