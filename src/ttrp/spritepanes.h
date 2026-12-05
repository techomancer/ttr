/*
 * The sprite panes (ttrp/DESIGN.md sections 6.2 and 6.5), docked under
 * the Layers pane:
 *
 * - Sheet: the whole sheet, shrunk to fit, its cells and the current one
 *   outlined. A click on a cell makes it current, or, while the sprite
 *   view is choosing a neighbour's cell, gives it that one.
 * - Preview: a run of cells played as an animation, from, to, frames a
 *   second, looping or back and forth, at the largest zoom that fits. It
 *   is not an editor; colour cycling shows in it too.
 */
#ifndef TTRP_SPRITEPANES_H
#define TTRP_SPRITEPANES_H

#include "canvas.h"
#include "render.h"
#include "uipane.h"

#include <X11/Intrinsic.h>

namespace ttrp {

class Picture;

class SheetPane : public UiPane {
public:
    SheetPane(ViewColors& vc, UiHost* host);
    void set_page(const Picture* p, const SpriteView* s);
    bool input(XEvent* ev);
    void draw(tw::ClientImage* frame, const Rect& wr, int level);

private:
    Rect body() const;
    /* The sheet as the pane shows it. */
    ViewGeom geom() const;

    const Picture* pic_;
    const SpriteView* sv_;
};

/* PreviewPane::input's controls. */
class PreviewPane : public UiPane {
public:
    PreviewPane(ViewColors& vc, UiHost* host, Widget timer_widget);
    ~PreviewPane();
    void set_page(const Picture* p, SpriteView* s);
    /* Shown or hidden: it plays while shown. */
    void show(bool on);
    /* Its height, in UI pixels. */
    static int height();
    bool input(XEvent* ev);
    void draw(tw::ClientImage* frame, const Rect& wr, int level);
    /* The timer (public for the C trampoline). */
    void tick();

private:
    enum {
        B_FROM_DOWN,
        B_FROM_UP,
        B_TO_DOWN,
        B_TO_UP,
        B_FPS_DOWN,
        B_FPS_UP,
        B_BOUNCE,
        B_PLAY,
        B_COUNT
    };
    int ncells() const;
    /* The run played: its first and last cell (reading order). */
    int first() const;
    int last() const;
    Rect anim() const;
    Rect button(int b) const;
    void timer(bool on);
    void restart();

    Widget tw_;
    XtIntervalId timer_;
    const Picture* pic_;
    SpriteView* sv_;
    bool shown_, playing_;
    int frame_i_, dir_;
};

} /* namespace ttrp */

#endif
