/*
 * A dock pane (ttrp/DESIGN.md section 1): Layers, Sheet or Preview,
 * painted like the rest of the UI in the column on the side away from
 * the toolbox. Each has a title bar with a close box; Ui places them,
 * draws them and gives them the button presses in them, and the motion
 * and release that follow.
 */
#ifndef TTRP_UIPANE_H
#define TTRP_UIPANE_H

#include "core.h"
#include "uipaint.h"

#include <X11/Xlib.h>

namespace tw {
class ClientImage;
}

namespace ttrp {

class UiHost;

/* The panes, top to bottom in the column. */
enum {
    PANE_LAYERS,
    PANE_SHEET,
    PANE_PREVIEW,
    PANE_COUNT
};

class UiPane : public UiPaint {
public:
    UiPane(ViewColors& vc, UiHost* host);

    void set_style(int u, bool bevels)
    {
        u_ = u;
        bevels_ = bevels;
    }
    /* Its rectangle in the window (from Ui's layout). */
    virtual void place(const Rect& r) { r_ = r; }
    Rect rect() const { return r_; }
    /* What it shows changed: draw again. */
    virtual void changed() { damage(); }
    /* Button presses, motion and releases in it; true if taken. */
    virtual bool input(XEvent* ev) = 0;
    /* Drawn at strength level (of 16), the window area wr of it. */
    virtual void draw(tw::ClientImage* frame, const Rect& wr, int level) = 0;

protected:
    /* The title bar: the face, the side lines, the title and the close
     * box, and the line under it. */
    void draw_head(const char* title);
    Rect close_box() const;
    void draw_button(const Rect& r, const char* label, bool on, bool dim);
    void damage();

    UiHost* host_;
    Rect r_;
};

/* The title bar's height and the panes' width, in UI pixels. */
const int k_pane_w = 124;
const int k_pane_head_h = 11;

} /* namespace ttrp */

#endif
