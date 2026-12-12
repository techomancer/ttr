/* The picture's window (canvas.h). */
#include "canvas.h"
#include "brush.h"
#include "mask.h"
#include "picture.h"
#include "xcolors.h"

#include "../../tw/canvas_widget.h"

#include <X11/IntrinsicP.h>

#include <stdlib.h>
#include <string.h>
#include <sys/time.h>
#include <X11/cursorfont.h>

namespace ttrp {

namespace {

struct Zoom {
    int num, den;
};

const Zoom k_zooms[] = {
    { 1, 8 }, { 1, 6 }, { 1, 4 }, { 1, 3 }, { 1, 2 }, { 1, 1 }, { 2, 1 }, { 3, 1 },
    { 4, 1 }, { 5, 1 }, { 6, 1 }, { 8, 1 }, { 10, 1 }, { 12, 1 }, { 16, 1 }, { 20, 1 },
    { 24, 1 }, { 32, 1 }
};
const int k_nzooms = (int)(sizeof(k_zooms) / sizeof(k_zooms[0]));
const int k_divider = 4;

/* The zoom step nearest to num / den. */
int zoom_index(int num, int den)
{
    double z = (double)num / den;
    int best = 0;
    double bd = 1e9;
    for (int i = 0; i < k_nzooms; i++) {
        double d = (double)k_zooms[i].num / k_zooms[i].den - z;
        if (d < 0)
            d = -d;
        if (d < bd) {
            bd = d;
            best = i;
        }
    }
    return best;
}

void canvas_cb(Widget, XtPointer client, XtPointer call)
{
    Canvas* c = (Canvas*)client;
    TwCanvasCallbackStruct* cb = (TwCanvasCallbackStruct*)call;
    switch (cb->reason) {
    case TW_CANVAS_EXPOSE:
        c->expose(cb->x, cb->y, cb->w, cb->h);
        break;
    case TW_CANVAS_RESIZE:
        c->resize_soon();
        break;
    default:
        c->input(cb->event);
        break;
    }
}

void settle_cb(XtPointer client, XtIntervalId*)
{
    ((Canvas*)client)->settled();
}

/* How long a new size must hold before the frame is made for it. */
const unsigned long k_settle_ms = 180;

void ants_cb(XtPointer client, XtIntervalId*)
{
    ((Canvas*)client)->ants_tick();
}

const unsigned long k_ants_ms = 160;
/* The longest a burst of events holds back a frame. */
const long k_frame_ms = 30;

long now_ms()
{
    struct timeval t;
    gettimeofday(&t, 0);
    return (long)(t.tv_sec % 1000000) * 1000 + (long)(t.tv_usec / 1000);
}

double now_ms_f()
{
    struct timeval t;
    gettimeofday(&t, 0);
    return (double)(t.tv_sec % 1000000) * 1000.0 + t.tv_usec / 1000.0;
}

Boolean idle_cb(XtPointer client)
{
    ((Canvas*)client)->idle_flush();
    return True;
}

Rect intersect(const Rect& a, const Rect& b)
{
    Rect r = a;
    r.clip(b);
    return r;
}

} /* namespace */

Canvas::Canvas(Widget parent, const char* name, ViewColors& vc, CanvasHost* host)
    : vc_(vc), host_(host), gc_(0), put_since_wait_(false), pic_(0), view_(0), mag_(false),
      npending_(0), brush_(0), brush_px_(0), brush_shape_(false), has_clear_(false),
      brush_shown_(true), cur_in_(false), cur_x_(0),
      cur_y_(0), grid_(0), sel_(0), phase_(0), edges_valid_(false), ants_id_(0), idle_id_(0), settle_id_(0),
      last_flush_ms_(0), drawn_px_(0), wait_ms_(0), path_closed_(false), over_(0), arrow_(false),
      highlight_(-1), onion_ok_(false)
{
    Arg a[12];
    int n = 0;
    XtSetArg(a[n], TwNvisual, vc.visual()); n++;
    XtSetArg(a[n], XmNdepth, vc.depth()); n++;
    XtSetArg(a[n], XmNcolormap, vc.colormap()); n++;
    /* Pixels of its own colormap, so Motif allocates none. */
    XtSetArg(a[n], XmNbackground, 0); n++;
    XtSetArg(a[n], XmNforeground, 0); n++;
    XtSetArg(a[n], XmNtopShadowColor, 0); n++;
    XtSetArg(a[n], XmNbottomShadowColor, 0); n++;
    XtSetArg(a[n], XmNhighlightColor, 0); n++;
    XtSetArg(a[n], XmNborderWidth, 0); n++;
    XtSetArg(a[n], XmNwidth, 640); n++;
    XtSetArg(a[n], XmNheight, 480); n++;
    w_ = TwCreateCanvas(parent, name, a, (Cardinal)n);
    XtAddCallback(w_, TwNcanvasCallback, canvas_cb, this);
}

Canvas::~Canvas()
{
    ants_timer(false);
    if (idle_id_)
        XtRemoveWorkProc(idle_id_);
    if (settle_id_)
        XtRemoveTimeOut(settle_id_);
    if (gc_)
        XFreeGC(XtDisplay(w_), gc_);
}

void Canvas::set_page(Picture* pic, PageView* view)
{
    pic_ = pic;
    view_ = view;
    if (view_ && view_->mag_num < 2)
        view_->mag_num = 8;
    layout();
    if (view_ && !view_->placed && XtIsRealized(w_))
        fit();
}

void Canvas::set_free(const Rect& r)
{
    bool same = r.x == free_.x && r.y == free_.y && r.w == free_.w && r.h == free_.h;
    free_ = r;
    if (!same && view_ && !view_->placed && frame_.image())
        fit();
}

void Canvas::layout()
{
    edges_valid_ = false;
    int W = w_->core.width, H = w_->core.height;
    if (W < 1)
        W = 1;
    if (H < 1)
        H = 1;
    if (mag_) {
        int left = W / 2 - k_divider / 2;
        geom_[VIEW_MAIN].area = Rect(0, 0, left, H);
        divider_ = Rect(left, 0, k_divider, H);
        geom_[VIEW_MAG].area = Rect(left + k_divider, 0, W - left - k_divider, H);
    } else {
        geom_[VIEW_MAIN].area = Rect(0, 0, W, H);
        divider_ = Rect();
        geom_[VIEW_MAG].area = Rect();
    }
    if (!view_)
        return;
    ViewGeom& m = geom_[VIEW_MAIN];
    m.num = view_->num;
    m.den = view_->den;
    m.ox = view_->ox;
    m.oy = view_->oy;
    ViewGeom& g = geom_[VIEW_MAG];
    g.num = view_->mag_num;
    g.den = 1;
    /* The centre of the part not under the tools. */
    Rect vis = g.area;
    if (!free_.empty())
        vis.clip(free_);
    if (vis.empty())
        vis = g.area;
    g.ox = vis.x - g.area.x + vis.w / 2 - view_->mag_cx * g.num - g.num / 2;
    g.oy = vis.y - g.area.y + vis.h / 2 - view_->mag_cy * g.num - g.num / 2;
}

bool Canvas::to_pic(int wx, int wy, int* px, int* py, int* view) const
{
    int v = view_at(wx, wy);
    if (view)
        *view = v;
    if (v == VIEW_NONE || !pic_)
        return false;
    *px = geom_[v].to_pic_x(wx);
    *py = geom_[v].to_pic_y(wy);
    return true;
}

int Canvas::view_at(int wx, int wy) const
{
    if (geom_[VIEW_MAIN].area.contains(wx, wy))
        return VIEW_MAIN;
    if (mag_ && geom_[VIEW_MAG].area.contains(wx, wy))
        return VIEW_MAG;
    return VIEW_NONE;
}

/* ---- the sprite view ---------------------------------------------------- */

bool Canvas::sprite() const
{
    if (!pic_ || !view_ || !view_->sprite.on)
        return false;
    const Grid& g = pic_->grid;
    const SpriteView& s = view_->sprite;
    return s.col >= 0 && s.row >= 0 && s.col < g.cols(pic_->width()) &&
           s.row < g.rows(pic_->height());
}

Rect Canvas::cell() const
{
    if (!pic_ || !view_)
        return Rect();
    return pic_->grid.cell(view_->sprite.col, view_->sprite.row);
}

Rect Canvas::slot(int k) const
{
    Rect c = cell();
    return Rect(c.x + (k % 3 - 1) * c.w, c.y + (k / 3 - 1) * c.h, c.w, c.h);
}

bool Canvas::slot_source(int k, Rect* src) const
{
    const SpriteView& s = view_->sprite;
    const Grid& g = pic_->grid;
    int c = s.col + k % 3 - 1, r = s.row + k / 3 - 1;
    if (k == 4 || s.arrange == ARR_SELF) {
        c = s.col;
        r = s.row;
    } else if (s.arrange == ARR_CHOSEN && s.chosen_col[k] >= 0) {
        c = s.chosen_col[k];
        r = s.chosen_row[k];
    }
    if (c < 0 || r < 0 || c >= g.cols(pic_->width()) || r >= g.rows(pic_->height()))
        return false;
    *src = g.cell(c, r);
    return true;
}

int Canvas::slot_at(int px, int py) const
{
    if (!sprite())
        return -1;
    for (int k = 0; k < 9; k++)
        if (slot(k).contains(px, py))
            return k;
    return -1;
}

bool Canvas::source(int px, int py, int* sx, int* sy) const
{
    if (!pic_)
        return false;
    if (sprite()) {
        int k = slot_at(px, py);
        Rect src;
        if (k < 0 || !slot_source(k, &src))
            return false;
        Rect s = slot(k);
        px += src.x - s.x;
        py += src.y - s.y;
    }
    if (px < 0 || py < 0 || px >= pic_->width() || py >= pic_->height())
        return false;
    *sx = px;
    *sy = py;
    return true;
}

void Canvas::sprite_changed()
{
    onion_ok_ = false;
    if (view_ && !view_->placed && frame_.image())
        fit();
    else
        clamp();
    redraw();
}

void Canvas::set_highlight(int k)
{
    if (k == highlight_)
        return;
    highlight_ = k;
    redraw();
}

Rect Canvas::content() const
{
    if (sprite()) {
        Rect c = cell();
        return Rect(c.x - c.w, c.y - c.h, 3 * c.w, 3 * c.h);
    }
    return pic_ ? pic_->bounds() : Rect();
}

void Canvas::clamp()
{
    if (!pic_ || !view_)
        return;
    const Rect& a = geom_[VIEW_MAIN].area;
    Rect c = content();
    int pw = floor_div(c.w * view_->num, view_->den);
    int ph = floor_div(c.h * view_->num, view_->den);
    /* Where the content's top left is drawn, from the view's. */
    int cx = floor_div(c.x * view_->num, view_->den), cy = floor_div(c.y * view_->num, view_->den);
    const int keep = 32;
    int kx = pw < keep ? pw : keep, ky = ph < keep ? ph : keep;
    if (view_->ox + cx > a.w - kx)
        view_->ox = a.w - kx - cx;
    if (view_->ox + cx < kx - pw)
        view_->ox = kx - pw - cx;
    if (view_->oy + cy > a.h - ky)
        view_->oy = a.h - ky - cy;
    if (view_->oy + cy < ky - ph)
        view_->oy = ky - ph - cy;
}

void Canvas::zoom_at(int dir, int wx, int wy)
{
    if (!pic_ || !view_)
        return;
    int v = view_at(wx, wy);
    if (v == VIEW_MAG) {
        mag_zoom(dir);
        return;
    }
    if (v != VIEW_MAIN)
        return;
    int i = zoom_index(view_->num, view_->den) + (dir > 0 ? 1 : -1);
    if (i < 0 || i >= k_nzooms)
        return;
    const ViewGeom& g = geom_[VIEW_MAIN];
    /* The picture point under the pointer stays there. */
    double px = (double)(wx - g.area.x - g.ox) * g.den / g.num;
    int num = k_zooms[i].num, den = k_zooms[i].den;
    double nx = (wx - g.area.x) - px * num / den;
    double py = (double)(wy - g.area.y - g.oy) * g.den / g.num;
    double ny = (wy - g.area.y) - py * num / den;
    view_->num = num;
    view_->den = den;
    view_->ox = (int)(nx < 0 ? nx - 0.5 : nx + 0.5);
    view_->oy = (int)(ny < 0 ? ny - 0.5 : ny + 0.5);
    view_->placed = true;
    clamp();
    redraw();
}

void Canvas::set_zoom(int num, int den)
{
    if (!view_)
        return;
    const ViewGeom& g = geom_[VIEW_MAIN];
    int cx = g.area.x + g.area.w / 2, cy = g.area.y + g.area.h / 2;
    double px = (double)(cx - g.area.x - g.ox) * g.den / g.num;
    double py = (double)(cy - g.area.y - g.oy) * g.den / g.num;
    view_->num = num;
    view_->den = den;
    view_->ox = (int)((cx - g.area.x) - px * num / den);
    view_->oy = (int)((cy - g.area.y) - py * num / den);
    view_->placed = true;
    clamp();
    redraw();
}

void Canvas::pan(int dx, int dy)
{
    if (!view_)
        return;
    view_->ox += dx;
    view_->oy += dy;
    view_->placed = true;
    clamp();
    redraw();
}

void Canvas::fit()
{
    if (!pic_ || !view_)
        return;
    Rect f = free_.empty() ? geom_[VIEW_MAIN].area : free_;
    f.clip(geom_[VIEW_MAIN].area);
    if (f.empty())
        f = geom_[VIEW_MAIN].area;
    int aw = f.w - 16, ah = f.h - 16;
    Rect c = content();
    int pick = 0;
    for (int i = k_nzooms - 1; i >= 0; i--) {
        int pw = floor_div(c.w * k_zooms[i].num, k_zooms[i].den);
        int ph = floor_div(c.h * k_zooms[i].num, k_zooms[i].den);
        if (pw <= aw && ph <= ah) {
            pick = i;
            break;
        }
    }
    view_->num = k_zooms[pick].num;
    view_->den = k_zooms[pick].den;
    int pw = floor_div(c.w * view_->num, view_->den);
    int ph = floor_div(c.h * view_->num, view_->den);
    view_->ox = f.x - geom_[VIEW_MAIN].area.x + (f.w - pw) / 2 - floor_div(c.x * view_->num, view_->den);
    view_->oy = f.y - geom_[VIEW_MAIN].area.y + (f.h - ph) / 2 - floor_div(c.y * view_->num, view_->den);
    redraw();
}

void Canvas::set_magnifier(bool on, int cx, int cy)
{
    mag_ = on;
    if (on && view_) {
        view_->mag_cx = cx;
        view_->mag_cy = cy;
    }
    layout();
    if (on && view_) {
        /* The magnified part in sight in the main view. */
        const ViewGeom& g = geom_[VIEW_MAIN];
        int wx = g.to_win_x(cx), wy = g.to_win_y(cy);
        if (!g.area.contains(wx, wy)) {
            view_->ox += g.area.x + g.area.w / 2 - wx;
            view_->oy += g.area.y + g.area.h / 2 - wy;
            clamp();
        }
    }
    redraw();
}

void Canvas::mag_centre(int cx, int cy)
{
    if (!view_)
        return;
    view_->mag_cx = cx;
    view_->mag_cy = cy;
    redraw();
}

void Canvas::fit_magnifier()
{
    if (!sprite() || !mag_)
        return;
    Rect c = cell();
    Rect vis = geom_[VIEW_MAG].area;
    if (!free_.empty())
        vis.clip(free_);
    static const int steps[] = { 32, 24, 20, 16, 12, 10, 8, 6, 5, 4, 3, 2 };
    int z = 2;
    for (int i = 0; i < (int)(sizeof(steps) / sizeof(steps[0])); i++)
        if (c.w * steps[i] <= vis.w - 16 && c.h * steps[i] <= vis.h - 16) {
            z = steps[i];
            break;
        }
    view_->mag_num = z;
    view_->mag_cx = c.x + c.w / 2;
    view_->mag_cy = c.y + c.h / 2;
    redraw();
}

void Canvas::mag_zoom(int dir)
{
    if (!view_)
        return;
    static const int steps[] = { 2, 3, 4, 5, 6, 8, 10, 12, 16, 20, 24, 32 };
    const int n = (int)(sizeof(steps) / sizeof(steps[0]));
    int i = 0;
    while (i < n - 1 && steps[i] < view_->mag_num)
        i++;
    i += dir > 0 ? 1 : -1;
    if (i < 0 || i >= n)
        return;
    view_->mag_num = steps[i];
    redraw();
}

void Canvas::set_brush(const Brush* b, unsigned long pixel, bool shape, const unsigned char* clear)
{
    /* Where it was drawn: the brush may have changed size since. */
    damage(drawn_brush_);
    if (cur_in_ && brush_shown_)
        damage(brush_pic_rect());
    brush_ = b;
    brush_px_ = pixel;
    brush_shape_ = shape;
    has_clear_ = clear != 0;
    if (clear && b)
        memcpy(clear_, clear, (size_t)b->bpp());
    if (cur_in_ && brush_shown_)
        damage(brush_pic_rect());
}

Rect Canvas::brush_pic_rect() const
{
    if (!brush_)
        return Rect();
    return Rect(cur_x_ - brush_->handle_x(), cur_y_ - brush_->handle_y(), brush_->width(),
                brush_->height());
}

void Canvas::pointer(int wx, int wy, bool in)
{
    int px = cur_x_, py = cur_y_;
    if (in && !to_pic(wx, wy, &px, &py))
        in = false;
    if (in == cur_in_ && px == cur_x_ && py == cur_y_)
        return;
    if (cur_in_ && brush_shown_)
        damage(brush_pic_rect());
    cur_in_ = in;
    cur_x_ = px;
    cur_y_ = py;
    if (cur_in_ && brush_shown_)
        damage(brush_pic_rect());
}

void Canvas::show_brush(bool on)
{
    if (on == brush_shown_)
        return;
    if (cur_in_)
        damage(brush_pic_rect());
    brush_shown_ = on;
}

void Canvas::set_marquee(const Rect& r)
{
    if (!marquee_.empty()) {
        Rect o = marquee_;
        o.x--, o.y--, o.w += 2, o.h += 2;
        damage(o);
    }
    marquee_ = r;
    if (!marquee_.empty()) {
        Rect o = marquee_;
        o.x--, o.y--, o.w += 2, o.h += 2;
        damage(o);
    }
}

void Canvas::damage(const Rect& r)
{
    if (r.empty())
        return;
    bool sp = sprite();
    bool onion_hit = false;
    if (sp && view_->sprite.onion > 0) {
        /* The cells the onion skin shows, around the current one. */
        const Grid& g = pic_->grid;
        int cols = g.cols(pic_->width());
        int i = view_->sprite.row * cols + view_->sprite.col, n = view_->sprite.onion;
        Rect span;
        for (int d = -n; d <= n; d++)
            if (i + d >= 0)
                span.unite(g.cell((i + d) % cols, (i + d) / cols));
        if (!intersect(span, r).empty()) {
            onion_hit = true;
            onion_ok_ = false;
        }
    }
    for (int v = 0; v < (mag_ ? 2 : 1); v++) {
        add_pending(geom_[v].to_win(r));
        if (!sp)
            continue;
        for (int k = 0; k < 9; k++) {
            Rect src, s = slot(k);
            if (!slot_source(k, &src))
                continue;
            Rect i = intersect(r, src);
            if (k == 4 && onion_hit)
                i = src;
            if (i.empty())
                continue;
            i.x += s.x - src.x;
            i.y += s.y - src.y;
            add_pending(geom_[v].to_win(i));
        }
    }
}

void Canvas::redraw()
{
    onion_ok_ = false;
    layout();
    npending_ = 0;
    add_pending(Rect(0, 0, w_->core.width, w_->core.height));
}

void Canvas::add_pending(const Rect& wr0)
{
    Rect wr = wr0;
    wr.clip(Rect(0, 0, w_->core.width, w_->core.height));
    if (wr.empty())
        return;
    /* Joined to a rectangle it overlaps or that grows by little for it
     * (strips side by side); when the list is full, to the one that
     * grows least. */
    long area = (long)wr.w * wr.h;
    int best = -1;
    long best_growth = 0;
    for (int i = 0; i < npending_; i++) {
        Rect u = pending_[i];
        u.unite(wr);
        long pa = (long)pending_[i].w * pending_[i].h;
        long growth = (long)u.w * u.h - pa;
        if (growth <= area + area / 4 + 64 || !intersect(pending_[i], wr).empty()) {
            pending_[i] = u;
            return;
        }
        if (best < 0 || growth < best_growth) {
            best = i;
            best_growth = growth;
        }
    }
    if (npending_ == k_max_pending) {
        pending_[best].unite(wr);
        return;
    }
    pending_[npending_++] = wr;
}

void Canvas::flush_soon()
{
    if (!npending_ || !XtIsRealized(w_))
        return;
    long t = now_ms();
    if (XEventsQueued(XtDisplay(w_), QueuedAfterReading) == 0 || t - last_flush_ms_ >= k_frame_ms ||
        t < last_flush_ms_) {
        flush();
        return;
    }
    if (!idle_id_)
        idle_id_ = XtAppAddWorkProc(XtWidgetToApplicationContext(w_), idle_cb, this);
}

void Canvas::idle_flush()
{
    idle_id_ = 0;
    flush();
}

void Canvas::flush()
{
    if (!npending_ || !XtIsRealized(w_))
        return;
    if (settle_id_ && frame_.image())
        return;
    last_flush_ms_ = now_ms();
    Display* dpy = XtDisplay(w_);
    if (!frame_.image() || frame_.width() != w_->core.width ||
        frame_.height() != w_->core.height) {
        resized();
        return;
    }
    if (!gc_)
        gc_ = XCreateGC(dpy, XtWindow(w_), 0, 0);
    if (put_since_wait_) {
        double t = now_ms_f();
        frame_.wait();
        wait_ms_ += now_ms_f() - t;
    }
    int i;
    for (i = 0; i < npending_; i++) {
        paint(pending_[i]);
        drawn_px_ += (double)pending_[i].w * pending_[i].h;
    }
    for (i = 0; i < npending_; i++) {
        Rect r = pending_[i];
        r.clip(Rect(0, 0, frame_.width(), frame_.height()));
        if (!r.empty())
            frame_.put(XtWindow(w_), gc_, r.x, r.y, r.x, r.y, r.w, r.h);
    }
    put_since_wait_ = true;
    npending_ = 0;
    XFlush(dpy);
}

void Canvas::paint(const Rect& wr)
{
    for (int v = 0; v < (mag_ ? 2 : 1); v++) {
        Rect a = intersect(wr, geom_[v].area);
        if (a.empty())
            continue;
        if (!pic_) {
            fill_frame(&frame_, a, vc_.overlay(OV_OUTSIDE));
            continue;
        }
        const Grid* grid = 0;
        if (grid_ && grid_->on() &&
            floor_div(grid_->w * geom_[v].num, geom_[v].den) >= 4 &&
            floor_div(grid_->h * geom_[v].num, geom_[v].den) >= 4)
            grid = grid_;
        if (sprite())
            paint_sprite(v, a, grid);
        else
            render(*pic_, vc_, geom_[v], a, grid, &frame_);
    }
    if (mag_) {
        Rect d = intersect(wr, divider_);
        if (!d.empty()) {
            fill_frame(&frame_, d, vc_.overlay(OV_BLACK));
            Rect mid(divider_.x + 1, d.y, divider_.w - 2, d.h);
            fill_frame(&frame_, intersect(mid, wr), vc_.overlay(OV_FRAME));
        }
        if (pic_) {
            /* The magnifier's part, framed in the main view. */
            Rect vis = geom_[VIEW_MAG].area;
            if (!free_.empty())
                vis.clip(free_);
            Rect box = geom_[VIEW_MAG].to_pic(vis);
            unsigned long f = vc_.overlay(OV_FRAME);
            draw_frame_rect(wr, box, VIEW_MAIN, f, vc_.overlay(OV_BLACK));
        }
    }
    if (pic_ && sel_)
        for (int v = 0; v < (mag_ ? 2 : 1); v++)
            scan_ants(wr, v, false);
    if (pic_ && !marquee_.empty())
        for (int v = 0; v < (mag_ ? 2 : 1); v++)
            draw_frame_rect(wr, marquee_, v, vc_.overlay(OV_WHITE), vc_.overlay(OV_BLACK));
    if (pic_ && path_.size() >= 2)
        for (int v = 0; v < (mag_ ? 2 : 1); v++)
            draw_path(wr, v);
    draw_brush(wr);
    if (over_)
        over_->draw_over(&frame_, wr);
}

/* The 3 x 3 slots of view v where a is: each the cell it shows, the
 * neighbours dimmed, the onion skin under the current cell, and a line
 * around it. */
void Canvas::paint_sprite(int v, const Rect& a, const Grid* grid)
{
    const ViewGeom& g = geom_[v];
    fill_frame(&frame_, a, vc_.overlay(OV_OUTSIDE));
    for (int k = 0; k < 9; k++) {
        Rect s = slot(k), src;
        Rect sw = g.to_win(s);
        sw.clip(a);
        if (sw.empty() || !slot_source(k, &src))
            continue;
        ViewGeom gs = g;
        gs.ox += floor_div((s.x - src.x) * g.num, g.den);
        gs.oy += floor_div((s.y - src.y) * g.num, g.den);
        /* Only the cell, though the slot's window pixels may round past
         * it when shrunk. */
        Rect cw = gs.to_win(src);
        cw.clip(sw);
        render(*pic_, vc_, gs, cw, grid, &frame_);
        if (k == 4 && view_->sprite.onion > 0)
            onion(gs, src, cw);
        if (k != 4 && view_->sprite.dim && k != highlight_)
            dim(cw);
    }
    /* The current cell's edge (and a highlighted neighbour's) just
     * outside it, where it does not hide its pixels. */
    if (g.num >= 2) {
        draw_frame_rect(a, slot(4), v, vc_.overlay(OV_WHITE), vc_.overlay(OV_BLACK));
        if (highlight_ >= 0 && highlight_ != 4)
            draw_frame_rect(a, slot(highlight_), v, vc_.overlay(OV_UI_ACC),
                            vc_.overlay(OV_UI_ACC));
    }
}

void Canvas::dim(const Rect& wr)
{
    unsigned long out = vc_.overlay(OV_OUTSIDE);
    for (int y = wr.y; y < wr.y + wr.h; y++)
        for (int x = wr.x; x < wr.x + wr.w; x++)
            put_pixel(&frame_, x, y, vc_.mix(get_pixel(&frame_, x, y), out, 9, x, y));
}

/* For each of the current cell's pixels that is clear: the nearest of
 * the cells before it (tinted red) or after it (blue) that has one
 * there, fainter the further it is. */
void Canvas::make_onion()
{
    onion_ok_ = true;
    Rect c = cell();
    int n = c.w * c.h;
    onion_px_.clear();
    onion_lv_.clear();
    for (int i = 0; i < n; i++) {
        onion_px_.push_back(0);
        onion_lv_.push_back(0);
    }
    const Grid& g = pic_->grid;
    int cols = g.cols(pic_->width()), rows = g.rows(pic_->height());
    int cur = view_->sprite.row * cols + view_->sprite.col;
    int depth = view_->sprite.onion;
    bool indexed = pic_->mode() == MODE_INDEXED;
    for (int y = 0; y < c.h; y++)
        for (int x = 0; x < c.w; x++) {
            unsigned char px[4];
            pic_->composite_pixel(c.x + x, c.y + y, px);
            if (indexed ? px[1] : px[3] == 255)
                continue;
            for (int d = 1; d <= depth; d++) {
                bool done = false;
                for (int side = -1; side <= 1 && !done; side += 2) {
                    int i = cur + side * d;
                    if (i < 0 || i >= cols * rows)
                        continue;
                    Rect o = g.cell(i % cols, i / cols);
                    unsigned char q[4];
                    pic_->composite_pixel(o.x + x, o.y + y, q);
                    int r, gg, b;
                    if (indexed) {
                        if (!q[1])
                            continue;
                        const unsigned char* e = pic_->colors.pal.c[q[0]];
                        r = e[0], gg = e[1], b = e[2];
                    } else {
                        if (q[3] < 128)
                            continue;
                        r = q[0], gg = q[1], b = q[2];
                    }
                    /* Tinted: half the colour's brightness, half red or blue. */
                    int l = (r * 3 + gg * 6 + b) / 20;
                    if (side < 0)
                        r = 128 + l, gg = l / 2, b = l / 2;
                    else
                        r = l / 2, gg = l / 2 + 32, b = 128 + l;
                    onion_px_[y * c.w + x] = vc_.any_pixel(r, gg, b > 255 ? 255 : b, x, y);
                    onion_lv_[y * c.w + x] = d == 1 ? 10 : d == 2 ? 7 : 4;
                    done = true;
                }
                if (done)
                    break;
            }
        }
}

void Canvas::onion(const ViewGeom& g, const Rect& src, const Rect& wr)
{
    if (!onion_ok_)
        make_onion();
    if (onion_lv_.size() != src.w * src.h)
        return;
    for (int y = wr.y; y < wr.y + wr.h; y++) {
        int cy = g.to_pic_y(y) - src.y;
        if (cy < 0 || cy >= src.h)
            continue;
        for (int x = wr.x; x < wr.x + wr.w; x++) {
            int cx = g.to_pic_x(x) - src.x;
            if (cx < 0 || cx >= src.w)
                continue;
            int i = cy * src.w + cx;
            if (onion_lv_[i])
                put_pixel(&frame_, x, y,
                          vc_.mix(get_pixel(&frame_, x, y), onion_px_[i], onion_lv_[i], x, y));
        }
    }
}

/* ---- the selection ------------------------------------------------------ */

void Canvas::set_selection(const Mask* m)
{
    if (sel_ && !sel_bounds_.empty())
        damage(sel_bounds_);
    sel_ = m && !m->empty() ? m : 0;
    sel_bounds_ = sel_ ? sel_->bounds() : Rect();
    if (sel_)
        damage(sel_bounds_);
    edges_valid_ = false;
    ants_timer(sel_ != 0);
}

void Canvas::ants_timer(bool on)
{
    if (ants_id_ && !on) {
        XtRemoveTimeOut(ants_id_);
        ants_id_ = 0;
    } else if (on && !ants_id_) {
        ants_id_ = XtAppAddTimeOut(XtWidgetToApplicationContext(w_), k_ants_ms, ants_cb, this);
    }
}

/* The ants are the window pixels that show a selected picture pixel
 * and touch (4 neighbours) one that shows an unselected one: a line one
 * window pixel wide just inside the edge, at every zoom. They are drawn
 * where wr is (collect: their places are kept for ants_tick instead). */
void Canvas::scan_ants(const Rect& wr, int v, bool collect)
{
    const ViewGeom& g = geom_[v];
    Rect sb = sel_bounds_;
    Rect r = g.to_win(Rect(sb.x - 1, sb.y - 1, sb.w + 2, sb.h + 2));
    r.clip(wr);
    r.clip(g.area);
    if (r.empty())
        return;
    /* Picture columns and rows of the window's, one more each side. */
    int* cx = (int*)malloc(sizeof(int) * (size_t)(r.w + 2));
    int* cy = (int*)malloc(sizeof(int) * (size_t)(r.h + 2));
    if (!cx || !cy) {
        free(cx);
        free(cy);
        return;
    }
    for (int i = 0; i < r.w + 2; i++)
        cx[i] = g.to_pic_x(r.x - 1 + i);
    for (int i = 0; i < r.h + 2; i++)
        cy[i] = g.to_pic_y(r.y - 1 + i);
    unsigned long light = vc_.overlay(OV_WHITE), dark = vc_.overlay(OV_BLACK);
    const Mask& m = *sel_;
    for (int j = 1; j <= r.h; j++) {
        int y = cy[j];
        for (int i = 1; i <= r.w; i++) {
            int x = cx[i];
            if (!m.at(x, y))
                continue;
            if (m.at(cx[i - 1], y) && m.at(cx[i + 1], y) && m.at(x, cy[j - 1]) &&
                m.at(x, cy[j + 1]))
                continue;
            int wx = r.x + i - 1, wy = r.y + j - 1;
            if (collect) {
                edges_.push_back(wx);
                edges_.push_back(wy);
            } else {
                put_pixel(&frame_, wx, wy, ((wx + wy + phase_) >> 2) & 1 ? light : dark);
            }
        }
    }
    free(cx);
    free(cy);
}

void Canvas::ants_tick()
{
    ants_id_ = 0;
    if (!sel_ || !pic_ || !XtIsRealized(w_)) {
        return;
    }
    ants_timer(true);
    flush();
    if (!frame_.image())
        return;
    phase_ = (phase_ + 7) & 7;
    if (!edges_valid_) {
        edges_.clear();
        for (int v = 0; v < (mag_ ? 2 : 1); v++)
            scan_ants(geom_[v].area, v, true);
        edges_valid_ = true;
    }
    if (edges_.empty())
        return;
    if (put_since_wait_)
        frame_.wait();
    /* The pixels, then what changed put in bands of 32 rows. */
    enum { k_band = 32 };
    int H = frame_.height();
    int nb = (H + k_band - 1) / k_band;
    Rect* bands = new Rect[nb];
    unsigned long light = vc_.overlay(OV_WHITE), dark = vc_.overlay(OV_BLACK);
    for (int i = 0; i + 1 < edges_.size(); i += 2) {
        int wx = edges_[i], wy = edges_[i + 1];
        put_pixel(&frame_, wx, wy, ((wx + wy + phase_) >> 2) & 1 ? light : dark);
        if (wy >= 0 && wy < H)
            bands[wy / k_band].add(wx, wy);
    }
    for (int b = 0; b < nb; b++) {
        if (bands[b].empty())
            continue;
        Rect r = bands[b];
        r.clip(Rect(0, 0, frame_.width(), frame_.height()));
        if (r.empty())
            continue;
        /* What is drawn over the ants. */
        if (!marquee_.empty())
            for (int v = 0; v < (mag_ ? 2 : 1); v++)
                draw_frame_rect(r, marquee_, v, light, dark);
        if (path_.size() >= 2)
            for (int v = 0; v < (mag_ ? 2 : 1); v++)
                draw_path(r, v);
        draw_brush(r);
        if (over_)
            over_->draw_over(&frame_, r);
        frame_.put(XtWindow(w_), gc_, r.x, r.y, r.x, r.y, r.w, r.h);
    }
    delete[] bands;
    put_since_wait_ = true;
    XFlush(XtDisplay(w_));
}

/* ---- the path of a shape being selected ------------------------------- */

Rect Canvas::path_bounds() const
{
    Rect b;
    for (int i = 0; i + 1 < path_.size(); i += 2)
        b.add(path_[i], path_[i + 1]);
    return b;
}

void Canvas::set_path(const int* xy, int n, bool closed)
{
    Rect old = path_bounds();
    if (!old.empty())
        damage(old);
    path_.clear();
    for (int i = 0; i < n * 2; i++)
        path_.push_back(xy[i]);
    path_closed_ = closed;
    Rect b = path_bounds();
    if (!b.empty())
        damage(b);
}

void Canvas::draw_path(const Rect& wr, int v)
{
    const ViewGeom& g = geom_[v];
    Rect clip = intersect(wr, g.area);
    if (clip.empty())
        return;
    int n = path_.size() / 2;
    int segs = path_closed_ ? n : n - 1;
    unsigned long light = vc_.overlay(OV_WHITE), dark = vc_.overlay(OV_BLACK);
    for (int s = 0; s < segs; s++) {
        int a = s, b = (s + 1) % n;
        /* The pixels' centres in the window. */
        int x0 = g.area.x + g.ox + floor_div((2 * path_[a * 2] + 1) * g.num, 2 * g.den);
        int y0 = g.area.y + g.oy + floor_div((2 * path_[a * 2 + 1] + 1) * g.num, 2 * g.den);
        int x1 = g.area.x + g.ox + floor_div((2 * path_[b * 2] + 1) * g.num, 2 * g.den);
        int y1 = g.area.y + g.oy + floor_div((2 * path_[b * 2 + 1] + 1) * g.num, 2 * g.den);
        /* Not worth walking if it misses the rectangle. */
        Rect sb(x0 < x1 ? x0 : x1, y0 < y1 ? y0 : y1, abs(x1 - x0) + 1, abs(y1 - y0) + 1);
        if (intersect(sb, clip).empty())
            continue;
        int dx = abs(x1 - x0), dy = -abs(y1 - y0);
        int sx = x0 < x1 ? 1 : -1, sy = y0 < y1 ? 1 : -1;
        int err = dx + dy, k = 0;
        for (;;) {
            if (clip.contains(x0, y0))
                put_pixel(&frame_, x0, y0, (k >> 2) & 1 ? light : dark);
            if (x0 == x1 && y0 == y1)
                break;
            int e2 = 2 * err;
            if (e2 >= dy) {
                err += dy;
                x0 += sx;
            }
            if (e2 <= dx) {
                err += dx;
                y0 += sy;
            }
            k++;
        }
    }
}

/* A frame just outside picture rectangle box in view v: dashes of p1
 * and p2. */
void Canvas::draw_frame_rect(const Rect& wr, const Rect& box, int v, unsigned long p1,
                             unsigned long p2)
{
    if (box.empty())
        return;
    const ViewGeom& g = geom_[v];
    int x0 = g.to_win_x(box.x) - 1, y0 = g.to_win_y(box.y) - 1;
    int x1 = g.area.x + g.ox + floor_div((box.x + box.w) * g.num + g.den - 1, g.den);
    int y1 = g.area.y + g.oy + floor_div((box.y + box.h) * g.num + g.den - 1, g.den);
    Rect clip = intersect(wr, g.area);
    if (clip.empty())
        return;
    int x, y;
    for (x = x0; x <= x1; x++) {
        unsigned long p = ((x >> 2) & 1) ? p1 : p2;
        if (clip.contains(x, y0))
            put_pixel(&frame_, x, y0, p);
        if (clip.contains(x, y1))
            put_pixel(&frame_, x, y1, p);
    }
    for (y = y0; y <= y1; y++) {
        unsigned long p = ((y >> 2) & 1) ? p1 : p2;
        if (clip.contains(x0, y))
            put_pixel(&frame_, x0, y, p);
        if (clip.contains(x1, y))
            put_pixel(&frame_, x1, y, p);
    }
}

void Canvas::draw_brush(const Rect& wr)
{
    if (!brush_ || !cur_in_ || !brush_shown_ || !pic_)
        return;
    Rect br = brush_pic_rect();
    drawn_brush_ = br;
    bool indexed = brush_->mode() == MODE_INDEXED;
    for (int v = 0; v < (mag_ ? 2 : 1); v++) {
        const ViewGeom& g = geom_[v];
        Rect clip = intersect(wr, g.area);
        if (clip.empty() || intersect(g.to_win(br), clip).empty())
            continue;
        for (int by = 0; by < brush_->height(); by++)
            for (int bx = 0; bx < brush_->width(); bx++) {
                const unsigned char* s = brush_->at(bx, by);
                if (!s[brush_->bpp() - 1])
                    continue;
                if (has_clear_ && !brush_->shape_only() &&
                    memcmp(s, clear_, (size_t)brush_->bpp()) == 0)
                    continue;
                Rect pr = g.to_win(Rect(br.x + bx, br.y + by, 1, 1));
                pr.clip(clip);
                if (pr.empty())
                    continue;
                unsigned long p;
                if (brush_->shape_only() || brush_shape_)
                    p = brush_px_;
                else if (indexed)
                    p = vc_.index_pixel(s[0]);
                else
                    p = vc_.rgb_pixel(s[0], s[1], s[2], pr.x, pr.y);
                fill_frame(&frame_, pr, p);
            }
    }
}

void Canvas::expose(int x, int y, int w, int h)
{
    /* Being resized: the frame there is, until the size holds. */
    bool old = settle_id_ && frame_.image();
    if (!old && (!frame_.image() || frame_.width() != w_->core.width ||
                 frame_.height() != w_->core.height)) {
        resized();
        return;
    }
    if (!gc_)
        gc_ = XCreateGC(XtDisplay(w_), XtWindow(w_), 0, 0);
    /* The event may be from before the window shrank. */
    Rect r(x, y, w, h);
    r.clip(Rect(0, 0, frame_.width(), frame_.height()));
    if (npending_ && !old) {
        add_pending(r);
        flush();
        return;
    }
    if (r.empty())
        return;
    frame_.put(XtWindow(w_), gc_, r.x, r.y, r.x, r.y, r.w, r.h);
    put_since_wait_ = true;
    XFlush(XtDisplay(w_));
}

void Canvas::resize_soon()
{
    if (!XtIsRealized(w_))
        return;
    /* The first size is acted on at once: there is no frame yet. */
    if (!frame_.image()) {
        resized();
        return;
    }
    if (settle_id_)
        XtRemoveTimeOut(settle_id_);
    settle_id_ = XtAppAddTimeOut(XtWidgetToApplicationContext(w_), k_settle_ms, settle_cb, this);
}

void Canvas::settled()
{
    settle_id_ = 0;
    resized();
}

void Canvas::resized()
{
    if (settle_id_) {
        XtRemoveTimeOut(settle_id_);
        settle_id_ = 0;
    }
    if (!XtIsRealized(w_))
        return;
    Display* dpy = XtDisplay(w_);
    arrow_ = !arrow_;
    set_arrow(!arrow_);
    int W = w_->core.width > 0 ? w_->core.width : 1, H = w_->core.height > 0 ? w_->core.height : 1;
    if (put_since_wait_)
        frame_.wait();
    put_since_wait_ = false;
    frame_.create(dpy, vc_.visual(), vc_.depth(), W, H);
    layout();
    host_->canvas_resized();
    if (view_ && !view_->placed)
        fit();
    else
        clamp();
    redraw();
    flush();
}

void Canvas::set_arrow(bool on)
{
    if (on == arrow_ || !XtIsRealized(w_))
        return;
    arrow_ = on;
    Display* dpy = XtDisplay(w_);
    static Cursor cross = 0, arrow = 0;
    if (!cross) {
        cross = XCreateFontCursor(dpy, XC_crosshair);
        arrow = XCreateFontCursor(dpy, XC_left_ptr);
    }
    XDefineCursor(dpy, XtWindow(w_), on ? arrow : cross);
}

void Canvas::input(XEvent* ev)
{
    host_->canvas_input(ev);
}

} /* namespace ttrp */
