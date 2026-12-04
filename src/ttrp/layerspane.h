/*
 * The Layers pane (ttrp/DESIGN.md sections 1 and 7): a dock pane, painted
 * like the rest of the UI, on the side away from the toolbox. At the top
 * the current layer's opacity, combine method and alpha lock, and the
 * layer buttons; under them the layers, top first, each with whether it
 * is shown, a small picture of it, its name and whether it is locked.
 * A click makes a layer current, a drag moves it, a double click on the
 * name renames it. Every change goes to the host, which records it.
 */
#ifndef TTRP_LAYERSPANE_H
#define TTRP_LAYERSPANE_H

#include "core.h"
#include "uipaint.h"

#include <X11/Xlib.h>

namespace ttrp {

class Picture;
class UiHost;

/* The pane's buttons (UiHost::layer_button). */
enum {
    LB_NEW,
    LB_DUP,
    LB_DEL,
    LB_MERGE,
    LB_RAISE,
    LB_LOWER,
    LB_COUNT
};

/* The properties the pane changes (UiHost::layer_set). */
enum {
    LP_VISIBLE,
    LP_LOCKED,
    LP_LOCK_ALPHA,
    LP_OPACITY,
    LP_COMBINE
};

class LayersPane : public UiPaint {
public:
    LayersPane(ViewColors& vc, UiHost* host);

    void set_style(int u, bool bevels);
    /* The pane's rectangle in the window (from Ui's layout). */
    void place(const Rect& r);
    Rect rect() const { return r_; }
    /* Width in UI pixels. */
    static int width();

    void set_picture(const Picture* p);
    /* The picture's layers or pixels changed: draw again. */
    void changed();

    /* Button presses, motion and releases in the pane (the caller has
     * checked it covers them); true if taken. */
    bool input(XEvent* ev);
    bool dragging() const { return drag_ != D_NONE; }
    /* Drawn at strength level (of 16), the window area wr of it. */
    void draw(tw::ClientImage* frame, const Rect& wr, int level);

private:
    enum Drag { D_NONE, D_ROW, D_OPACITY };

    Rect close_box() const;
    Rect opacity() const;
    Rect combine() const;
    Rect lock_alpha() const;
    Rect button(int b) const;
    Rect list() const;
    int rows_shown() const;
    /* Row k from the top of the list (layer nlayers - 1 - scroll - k). */
    Rect row(int k) const;
    Rect eye(int k) const;
    Rect lock(int k) const;
    Rect thumb(int k) const;
    int layer_of_row(int k) const;
    int row_at(int y) const;
    /* The gap between rows nearest y, and the layer index a dragged
     * layer from takes when dropped there. */
    int gap_at(int y) const;
    int drop_index(int gap, int from) const;
    void scroll(int d);
    void opacity_to(int x, bool commit);

    void damage();
    void draw_all();
    void draw_button(const Rect& r, const char* label, bool on, bool dim);
    void draw_row(int k);
    void draw_thumb(const Rect& r, int layer);

    UiHost* host_;
    const Picture* pic_;
    Rect r_;
    int scroll_;
    Drag drag_;
    int drag_layer_, grab_y_;
    bool moved_;
    int drop_;                  /* the gap (above list row drop_) a row drag is over, -1 none */
    Time last_click_;
    int last_layer_;
};

} /* namespace ttrp */

#endif
