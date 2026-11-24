/*
 * tx/toolbar.h - a toolbar as Windows 2000 has it: flat buttons with
 * icons that raise when the pointer is on them, separators between
 * groups, toggles that stay pressed while on. The icons are SVG (drawn
 * on a 16 pixel grid, data/icons/tool/), rendered at the UI scale on the
 * buttons' own colour, with a greyed copy for a button that is off. A
 * button's tip goes to the program (its status bar) while the pointer
 * is on it, and is the tool tip where Motif has them (2.3).
 */
#ifndef TX_TOOLBAR_H
#define TX_TOOLBAR_H

#include "core/vector.h"

#include <X11/Intrinsic.h>

namespace tx {

class Toolbar {
public:
    typedef void (*Pressed)(void* data, int id);
    /* text: the tip of the button the pointer went on, or 0 when it left. */
    typedef void (*Hint)(void* data, const char* text);

    /* The toolbar's row (managed) in parent; the program attaches it. */
    Toolbar(Widget parent, const char* name, Pressed pressed, void* data);
    ~Toolbar();
    Widget widget() const { return box_; }

    /* A button: its icon's SVG text and its tip ("Back (Alt+Left)").
     * A toggle looks pressed while it is on (set_on). */
    void add(int id, const char* svg, const char* tip, bool toggle = false);
    void separator();
    void set_sensitive(int id, bool on);
    void set_on(int id, bool on);
    void set_hint(Hint fn, void* data);
    /* The icons drawn again on the buttons' colour (a new UI theme). */
    void recolor();

    /* The icons' size in pixels at the UI scale: a multiple of 16, so
     * the pixel art stays sharp. */
    static int icon_size();

private:
    Toolbar(const Toolbar&);
    Toolbar& operator=(const Toolbar&);

    struct Button {
        Toolbar* bar;
        int id;
        const char* svg;
        const char* tip;
        Widget w;
        bool toggle, on, inside;
        Pixmap normal, greyed;
        Pixel top, bottom, bg;      /* its shadows when raised; its colour */
    };

    Button* find(int id);
    void draw(Button* b);
    void flat(Button* b);
    static void activate_cb(Widget w, XtPointer closure, XtPointer call);
    static void crossing(Widget w, XtPointer closure, XEvent* ev, Boolean* go_on);

    Widget box_;
    Pressed pressed_;
    void* data_;
    Hint hint_;
    void* hint_data_;
    ttr::Vector<Button*> buttons_;
};

} /* namespace tx */

#endif
