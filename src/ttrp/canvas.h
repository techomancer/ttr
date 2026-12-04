/*
 * The picture's window (ttrp/DESIGN.md sections 1 and 8): a TwCanvas in
 * the view visual, showing a page through the main view and, when it is
 * on, the magnifier beside it. Painting tells it which picture area
 * changed (damage); flush() draws what changed in both views and puts it
 * on the screen. It draws the overlays too: the brush under the pointer,
 * the rectangle being cut, the magnifier's frame, grid lines.
 */
#ifndef TTRP_CANVAS_H
#define TTRP_CANVAS_H

#include "core.h"
#include "render.h"

#include "../core/vector.h"

#include "../../tw/ximage.h"

#include <Xm/Xm.h>

namespace ttrp {

class Brush;
class Mask;
class Picture;
class ViewColors;
struct Grid;

/* A page's place in the window: the main view's zoom and position, and
 * the magnifier's zoom and centre. */
struct PageView {
    int num, den, ox, oy;
    bool placed;            /* moved or zoomed by the user; until then fitted to the window */
    int mag_num, mag_cx, mag_cy;
    PageView() : num(1), den(1), ox(0), oy(0), placed(false), mag_num(8), mag_cx(0), mag_cy(0) {}
};

class CanvasHost {
public:
    virtual ~CanvasHost() {}
    /* An event in the window (keys, buttons, motion, crossing). */
    virtual void canvas_input(XEvent* ev) = 0;
    /* The window's size changed. */
    virtual void canvas_resized() {}
};

/* What is drawn over everything else: the painted UI (ui.h). */
class CanvasOverlay {
public:
    virtual ~CanvasOverlay() {}
    /* Window rectangle wr of the frame, after the picture and the rest. */
    virtual void draw_over(tw::ClientImage* frame, const Rect& wr) = 0;
};

enum {
    VIEW_MAIN,
    VIEW_MAG,
    VIEW_NONE = -1
};

class Canvas {
public:
    Canvas(Widget parent, const char* name, ViewColors& vc, CanvasHost* host);
    ~Canvas();

    Widget widget() const { return w_; }

    /* What it shows (both may change between calls; then redraw()). */
    void set_page(Picture* pic, PageView* view);
    /* The part of the window not under the tools (full screen), where a
     * picture is fitted and centred. */
    void set_free(const Rect& r);

    /* Window to picture pixels (rounded down), through the view at
     * x, y; false if there is no picture or x, y is on the divider. */
    bool to_pic(int wx, int wy, int* px, int* py, int* view = 0) const;
    int view_at(int wx, int wy) const;
    const ViewGeom& geom(int view) const { return geom_[view]; }

    /* Zoom of the view under x, y one step in (dir > 0) or out, keeping
     * the pixel under x, y where it is. */
    void zoom_at(int dir, int wx, int wy);
    void set_zoom(int num, int den);
    /* The main view moved by dx, dy window pixels. */
    void pan(int dx, int dy);
    /* The picture fitted in the free area and centred (again at each
     * resize until the view is placed). */
    void fit();

    bool magnifier() const { return mag_; }
    /* On centred on picture pixel cx, cy (off: they do not matter). */
    void set_magnifier(bool on, int cx, int cy);
    void mag_centre(int cx, int cy);
    void mag_zoom(int dir);
    int mag_zoom() const { return view_ ? view_->mag_num : 8; }

    /* The brush under the pointer: shape-only brushes in 'pixel', others
     * in their own colours, or also in 'pixel' if shape. Pixels equal to
     * 'clear' (the brush's bpp bytes; 0: none) are not shown: they are
     * not painted (BG in Matte). b == 0: none. */
    void set_brush(const Brush* b, unsigned long pixel, bool shape, const unsigned char* clear);
    /* The pointer, in window pixels; in false: it left the window. */
    void pointer(int wx, int wy, bool in);
    /* The pointer's picture pixel (valid when pointer_in()). */
    bool pointer_in() const { return cur_in_; }
    int pointer_x() const { return cur_x_; }
    int pointer_y() const { return cur_y_; }
    /* Hide the brush (while a shape is dragged it is in the picture). */
    void show_brush(bool on);
    /* The rectangle being cut, in picture pixels; empty for none. */
    void set_marquee(const Rect& r);
    void set_grid(const Grid* g) { grid_ = g; }
    /* The selection, shown with marching ants (0: none). Call again
     * whenever the mask changes. */
    void set_selection(const Mask* m);
    /* A shape being drawn to select: n points (x then y, picture
     * pixels) joined by dashed lines through the pixels' centres; n == 0
     * for none. */
    void set_path(const int* xy, int n, bool closed);

    void set_overlay(CanvasOverlay* o) { over_ = o; }
    /* The arrow pointer (over the UI) or the crosshair. */
    void set_arrow(bool on);

    /* Picture area r changed. */
    void damage(const Rect& r);
    /* Window area wr is to be drawn again. */
    void damage_win(const Rect& wr) { add_pending(wr); }
    /* Everything is to be drawn again (the zoom, the page, the palette). */
    void redraw();
    /* Draw what changed. */
    void flush();
    /* Draw what changed once the events queued are handled (from an
     * idle work procedure), or now if none are or the last frame is
     * a frame time old: one frame for a burst of events. */
    void flush_soon();
    /* Window pixels drawn and milliseconds spent waiting for the server
     * so far (TTRP_TRACE). */
    double drawn_px() const { return drawn_px_; }
    double wait_ms() const { return wait_ms_; }

    /* Callbacks (public for the C trampolines). */
    void expose(int x, int y, int w, int h);
    void resized();
    void input(XEvent* ev);
    void ants_tick();
    void idle_flush();

private:
    Canvas(const Canvas&);
    Canvas& operator=(const Canvas&);

    void layout();
    void add_pending(const Rect& wr);
    void paint(const Rect& wr);
    void draw_brush(const Rect& wr);
    void draw_frame_rect(const Rect& wr, const Rect& box, int view, unsigned long p1,
                         unsigned long p2);
    Rect brush_pic_rect() const;
    void scan_ants(const Rect& wr, int v, bool collect);
    void draw_path(const Rect& wr, int v);
    Rect path_bounds() const;
    void ants_timer(bool on);
    void damage_overlays();
    void clamp();

    Widget w_;
    ViewColors& vc_;
    CanvasHost* host_;
    GC gc_;
    tw::ClientImage frame_;
    bool put_since_wait_;
    Picture* pic_;
    PageView* view_;
    Rect free_;
    bool mag_;
    ViewGeom geom_[2];
    Rect divider_;
    enum { k_max_pending = 16 };
    Rect pending_[k_max_pending];
    int npending_;
    const Brush* brush_;
    unsigned long brush_px_;
    bool brush_shape_;
    bool has_clear_;
    unsigned char clear_[4];
    bool brush_shown_;
    Rect drawn_brush_;          /* picture pixels where it was last drawn */
    bool cur_in_;
    int cur_x_, cur_y_;
    Rect marquee_;
    const Grid* grid_;
    const Mask* sel_;
    Rect sel_bounds_;
    int phase_;
    bool edges_valid_;
    ttr::Vector<int> edges_;    /* window x, y of the ants' pixels */
    XtIntervalId ants_id_;
    XtWorkProcId idle_id_;
    long last_flush_ms_;
    double drawn_px_, wait_ms_;
    ttr::Vector<int> path_;
    bool path_closed_;
    CanvasOverlay* over_;
    bool arrow_;
};

} /* namespace ttrp */

#endif
