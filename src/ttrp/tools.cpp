/* The drawing tools (tools.h). */
#include "tools.h"
#include "brush.h"
#include "paint.h"
#include "picture.h"

#include <math.h>
#include <stdlib.h>

namespace ttrp {

namespace {

const char* const k_names[T_COUNT] = {
    "Dotted freehand", "Freehand", "Line", "Curve", "Fill", "Airbrush", "Rectangle",
    "Filled rectangle", "Circle", "Filled circle", "Ellipse", "Filled ellipse", "Polygon",
    "Filled polygon", "Cut brush", "Pick colour", "Select rectangle", "Select ellipse",
    "Lasso", "Magic wand"
};

/* x, y kept to 0, 45 or 90 degrees from ax, ay. */
void constrain_line(int ax, int ay, int* x, int* y)
{
    int dx = *x - ax, dy = *y - ay;
    int adx = abs(dx), ady = abs(dy);
    if (adx > 2 * ady)
        *y = ay;
    else if (ady > 2 * adx)
        *x = ax;
    else {
        int d = adx > ady ? adx : ady;
        *x = ax + (dx < 0 ? -d : d);
        *y = ay + (dy < 0 ? -d : d);
    }
}

Rect corners(int ax, int ay, int x, int y)
{
    int x0 = ax < x ? ax : x, y0 = ay < y ? ay : y;
    return Rect(x0, y0, abs(x - ax) + 1, abs(y - ay) + 1);
}

} /* namespace */

const char* tool_name(int t)
{
    return t >= 0 && t < T_COUNT ? k_names[t] : "";
}

Tools::Tools(ToolsHost* host)
    : host_(host), tool_(T_FREEHAND), button_(0), right_(false), ax_(0), ay_(0), ex_(0), ey_(0),
      curve_(0), near_(1), painter_(0), lx_(0), ly_(0), stroke_before_(0), preview_(0),
      sel_op_(SEL_REPLACE), by_colour_(false), lasso_click_(false), moving_(false), float_(0),
      hole_bg_(false), fx_(0), fy_(0), mdx_(0), mdy_(0), grab_x_(0), grab_y_(0)
{
}

Tools::~Tools()
{
    done_painter();
    delete float_;
}

bool Tools::busy() const
{
    return button_ != 0 || curve_ != 0 || !poly_.empty() || painter_ != 0;
}

bool Tools::every_point() const
{
    if (painter_)
        return true;
    return tool_ == T_LASSO && button_ && !lasso_click_ && !moving_;
}

void Tools::set_tool(int t)
{
    if (t == tool_)
        return;
    drop();
    cancel();
    tool_ = t;
}

/* Undoing the preview leaves it to redo: an empty step drops it. */
void Tools::discard_redo()
{
    Picture* p = host_->tools_picture();
    if (p && p->undo.can_redo()) {
        p->undo.begin("");
        p->undo.end();
    }
}

/* The shape shown is the one painted. */
void Tools::keep()
{
    if (preview_)
        host_->tools_changed();
    preview_ = 0;
}

void Tools::retract()
{
    Picture* p = host_->tools_picture();
    if (preview_ && p && p->undo.top() == preview_) {
        bool all = false;
        Rect r = p->undo.undo(&all);
        host_->tools_damage(all ? p->bounds() : r);
    }
    preview_ = 0;
}

/* A filled shape also gets its outline in the brush when the brush is
 * more than one pixel: the same edge as the unfilled shape's, so a big
 * or cut (or text) brush is not ignored. It goes over the fill. A
 * pattern fill already paints with the brush (tiled): no outline. */
bool Tools::outlined() const
{
    const PaintState& st = host_->tools_state();
    const Brush* b = st.brush;
    return b && (b->width() > 1 || b->height() > 1) && st.fill.kind != FILL_PATTERN;
}

void Tools::paint_shape(Painter& p, int x, int y, bool shift)
{
    switch (tool_) {
    case T_LINE:
    case T_CURVE:
        if (shift)
            constrain_line(ax_, ay_, &x, &y);
        if (tool_ == T_CURVE && curve_ == 2)
            p.curve(ax_, ay_, ex_, ey_, x, y);
        else
            p.line(ax_, ay_, x, y, false);
        break;
    case T_RECT:
    case T_FRECT: {
        if (shift) {
            int d = abs(x - ax_) > abs(y - ay_) ? abs(x - ax_) : abs(y - ay_);
            x = ax_ + (x < ax_ ? -d : d);
            y = ay_ + (y < ay_ ? -d : d);
        }
        Rect r = corners(ax_, ay_, x, y);
        if (tool_ == T_FRECT)
            p.fill_rect(r);
        if (tool_ == T_RECT || outlined())
            p.rect(r);
        break;
    }
    case T_CIRCLE:
    case T_FCIRCLE:
    case T_ELLIPSE:
    case T_FELLIPSE: {
        int rx = abs(x - ax_), ry = abs(y - ay_);
        if (tool_ == T_CIRCLE || tool_ == T_FCIRCLE || shift) {
            double d = sqrt((double)(x - ax_) * (x - ax_) + (double)(y - ay_) * (y - ay_));
            if (tool_ == T_ELLIPSE || tool_ == T_FELLIPSE)
                d = rx > ry ? rx : ry;
            rx = ry = (int)(d + 0.5);
        }
        if (tool_ == T_FCIRCLE || tool_ == T_FELLIPSE)
            p.fill_ellipse(ax_, ay_, rx, ry);
        if (tool_ == T_CIRCLE || tool_ == T_ELLIPSE || outlined())
            p.ellipse(ax_, ay_, rx, ry);
        break;
    }
    case T_POLY:
    case T_FPOLY: {
        /* The corners so far and the side to the pointer. */
        int n = poly_.size() / 2;
        int* xy = (int*)malloc(sizeof(int) * (size_t)(n + 1) * 2);
        if (!xy)
            break;
        for (int i = 0; i < n * 2; i++)
            xy[i] = poly_[i];
        if (shift && n > 0)
            constrain_line(xy[n * 2 - 2], xy[n * 2 - 1], &x, &y);
        xy[n * 2] = x;
        xy[n * 2 + 1] = y;
        p.polygon(xy, n + 1, false);
        free(xy);
        break;
    }
    default:
        break;
    }
}

void Tools::preview(int x, int y, bool shift)
{
    Picture* pic = host_->tools_picture();
    if (!pic)
        return;
    /* The layer's tiles as the last shape left them, to damage only what
     * the new one changes: a shape dragged out changes little a step. */
    Layer* l = pic->layer(pic->current());
    Tile** was = 0;
    Rect gone;
    bool all = false;
    if (preview_ && pic->undo.top() == preview_) {
        was = (Tile**)malloc(sizeof(Tile*) * (size_t)l->ntiles());
        if (was)
            for (int i = 0; i < l->ntiles(); i++) {
                was[i] = l->tile(i);
                tile_ref(was[i]);
            }
        gone = pic->undo.undo(&all);
    }
    preview_ = 0;
    unsigned before = pic->undo.top();
    Painter p(*pic, host_->tools_state(), right_);
    p.begin(tool_name(tool_));
    paint_shape(p, x, y, shift);
    p.end();
    unsigned now = pic->undo.top();
    preview_ = now != before ? now : 0;
    if (all || !was || pic->layer(pic->current()) != l) {
        host_->tools_damage(all ? pic->bounds() : gone);
        host_->tools_damage(p.dirty());
    } else {
        Rect area = gone;
        area.unite(p.dirty());
        area.clip(pic->bounds());
        const int band = 16;
        for (int ty = area.y / k_tile; !area.empty() && ty <= (area.y + area.h - 1) / k_tile; ty++)
            for (int tx = area.x / k_tile; tx <= (area.x + area.w - 1) / k_tile; tx++) {
                int i = ty * l->tiles_x() + tx;
                for (int y0 = 0; y0 < k_tile; y0 += band) {
                    Rect d = tile_diff(was[i], l->tile(i), l->bpp(), y0, y0 + band);
                    if (d.empty())
                        continue;
                    d.x += tx * k_tile;
                    d.y += ty * k_tile;
                    host_->tools_damage(d);
                }
            }
    }
    if (was) {
        for (int i = 0; i < l->ntiles(); i++)
            tile_unref(was[i]);
        free(was);
    }
}

void Tools::done_painter()
{
    if (!painter_)
        return;
    painter_->finish();
    painter_->end();
    host_->tools_damage(painter_->take_damage());
    delete painter_;
    painter_ = 0;
    host_->tools_timer(false);
    Picture* pic = host_->tools_picture();
    if (pic && pic->undo.top() != stroke_before_)
        host_->tools_changed();
}

void Tools::press(int x, int y, int button, bool shift, bool ctrl, bool double_click)
{
    Picture* pic = host_->tools_picture();
    if (!pic)
        return;
    if (is_select_tool(tool_)) {
        select_press(x, y, button, shift, ctrl, double_click);
        return;
    }
    bool right = button == 3;
    switch (tool_) {
    case T_DOTS:
    case T_FREEHAND:
    case T_AIRBRUSH:
        if (button_)
            return;
        button_ = button;
        stroke_before_ = pic->undo.top();
        painter_ = new Painter(*pic, host_->tools_state(), right);
        painter_->begin(tool_name(tool_));
        if (tool_ == T_DOTS)
            painter_->dab(x, y);
        else if (tool_ == T_FREEHAND)
            painter_->freehand(x, y);
        else {
            painter_->airbrush(x, y);
            host_->tools_timer(true);
        }
        lx_ = x;
        ly_ = y;
        host_->tools_damage(painter_->take_damage());
        break;
    case T_FILL: {
        unsigned before = pic->undo.top();
        Painter p(*pic, host_->tools_state(), right);
        p.begin("Fill");
        p.flood(x, y);
        p.end();
        host_->tools_damage(p.dirty());
        if (pic->undo.top() != before)
            host_->tools_changed();
        break;
    }
    case T_PICK:
        host_->tools_picked(x, y, button);
        break;
    case T_CUT:
        if (button_)
            return;
        button_ = button;
        ax_ = x;
        ay_ = y;
        host_->tools_marquee(corners(ax_, ay_, x, y));
        break;
    case T_CURVE:
        if (curve_ == 2) {
            /* The bend is where it is: the curve stays. */
            curve_ = 0;
            keep();
            return;
        }
        /* fall through */
    case T_LINE:
    case T_RECT:
    case T_FRECT:
    case T_CIRCLE:
    case T_FCIRCLE:
    case T_ELLIPSE:
    case T_FELLIPSE:
        if (button_)
            return;
        button_ = button;
        right_ = right;
        ax_ = x;
        ay_ = y;
        if (tool_ == T_CURVE)
            curve_ = 1;
        preview(x, y, shift);
        break;
    case T_POLY:
    case T_FPOLY: {
        int n = poly_.size() / 2;
        if (n == 0) {
            right_ = right;
            poly_.push_back(x);
            poly_.push_back(y);
            preview(x, y, shift);
            return;
        }
        if (shift)
            constrain_line(poly_[n * 2 - 2], poly_[n * 2 - 1], &x, &y);
        bool closes = n >= 2 && abs(x - poly_[0]) <= near_ && abs(y - poly_[1]) <= near_;
        bool same = x == poly_[n * 2 - 2] && y == poly_[n * 2 - 1];
        if (closes || (double_click && n >= 2)) {
            finish_poly(true);
            return;
        }
        if (!same) {
            poly_.push_back(x);
            poly_.push_back(y);
        }
        preview(x, y, shift);
        break;
    }
    default:
        break;
    }
}

void Tools::motion(int x, int y, bool shift)
{
    if (is_select_tool(tool_)) {
        if (moving_) {
            int dx = x - grab_x_, dy = y - grab_y_;
            if (dx != mdx_ || dy != mdy_) {
                host_->tools_moved(dx - mdx_, dy - mdy_);
                mdx_ = dx;
                mdy_ = dy;
                preview_move();
            }
        } else if (tool_ == T_LASSO && !poly_.empty()) {
            int n = poly_.size() / 2;
            if (button_ && !lasso_click_ &&
                (x != poly_[n * 2 - 2] || y != poly_[n * 2 - 1])) {
                poly_.push_back(x);
                poly_.push_back(y);
            }
            show_select_path(x, y);
        } else if (button_) {
            show_select_path(x, y);
        }
        return;
    }
    switch (tool_) {
    case T_DOTS:
    case T_FREEHAND:
    case T_AIRBRUSH:
        if (!painter_)
            return;
        if (tool_ == T_DOTS)
            painter_->dab(x, y);
        else if (tool_ == T_FREEHAND)
            painter_->freehand(x, y);
        else
            painter_->airbrush(x, y);
        lx_ = x;
        ly_ = y;
        host_->tools_damage(painter_->take_damage());
        break;
    case T_CUT:
        if (button_)
            host_->tools_marquee(corners(ax_, ay_, x, y));
        break;
    case T_CURVE:
        if (button_ || curve_ == 2)
            preview(x, y, shift);
        break;
    case T_LINE:
    case T_RECT:
    case T_FRECT:
    case T_CIRCLE:
    case T_FCIRCLE:
    case T_ELLIPSE:
    case T_FELLIPSE:
        if (button_)
            preview(x, y, shift);
        break;
    case T_POLY:
    case T_FPOLY:
        if (!poly_.empty())
            preview(x, y, shift);
        break;
    default:
        break;
    }
}

void Tools::release(int x, int y, int button, bool shift)
{
    if (button != button_)
        return;
    if (is_select_tool(tool_)) {
        button_ = 0;
        if (moving_) {
            moving_ = false;
            return;
        }
        if (tool_ == T_LASSO) {
            if (lasso_click_)
                return;
            if (poly_.size() <= 4) {
                /* A click: corner by corner from here. */
                lasso_click_ = true;
                show_select_path(x, y);
                return;
            }
        }
        if (tool_ != T_WAND)
            select_done(x, y);
        return;
    }
    switch (tool_) {
    case T_DOTS:
    case T_FREEHAND:
    case T_AIRBRUSH:
        button_ = 0;
        done_painter();
        break;
    case T_CUT:
        button_ = 0;
        host_->tools_marquee(Rect());
        host_->tools_cut(corners(ax_, ay_, x, y), button == 3);
        break;
    case T_CURVE:
        button_ = 0;
        if (shift)
            constrain_line(ax_, ay_, &x, &y);
        ex_ = x;
        ey_ = y;
        if (x == ax_ && y == ay_) {
            /* A click, no line: a dot. */
            curve_ = 0;
            keep();
            break;
        }
        curve_ = 2;
        preview(x, y, false);
        break;
    case T_LINE:
    case T_RECT:
    case T_FRECT:
    case T_CIRCLE:
    case T_FCIRCLE:
    case T_ELLIPSE:
    case T_FELLIPSE:
        button_ = 0;
        preview(x, y, shift);
        keep();
        break;
    default:
        button_ = 0;
        break;
    }
}

void Tools::tick()
{
    if (painter_ && tool_ == T_AIRBRUSH) {
        painter_->airbrush(lx_, ly_);
        host_->tools_damage(painter_->take_damage());
    }
}

void Tools::finish_poly(bool paint)
{
    retract();
    discard_redo();
    int n = poly_.size() / 2;
    Picture* pic = host_->tools_picture();
    if (paint && pic && n >= 1) {
        int* xy = (int*)malloc(sizeof(int) * (size_t)n * 2);
        if (xy) {
            for (int i = 0; i < n * 2; i++)
                xy[i] = poly_[i];
            unsigned before = pic->undo.top();
            Painter p(*pic, host_->tools_state(), right_);
            p.begin(tool_name(tool_));
            bool filled = tool_ == T_FPOLY && n >= 3;
            if (filled)
                p.fill_polygon(xy, n);
            if (!filled || outlined())
                p.polygon(xy, n, n >= 3);
            p.end();
            host_->tools_damage(p.dirty());
            free(xy);
            if (pic->undo.top() != before)
                host_->tools_changed();
        }
    }
    poly_.clear();
}

void Tools::finish()
{
    if (float_) {
        drop();
        return;
    }
    if (tool_ == T_LASSO && lasso_click_) {
        select_done(lx_, ly_);
        return;
    }
    if (!poly_.empty())
        finish_poly(true);
    else if (curve_ == 2) {
        curve_ = 0;
        keep();
    }
}

bool Tools::cancel()
{
    bool any = busy() || float_ != 0;
    if (float_) {
        /* The pixels back where they were. */
        retract();
        discard_redo();
        host_->tools_moved(-mdx_, -mdy_);
        unfloat();
    }
    if (is_select_tool(tool_)) {
        host_->tools_marquee(Rect());
        host_->tools_path(0, 0, false);
        poly_.clear();
        lasso_click_ = false;
    }
    if (painter_) {
        /* A stroke stays: it was painted as it went. */
        button_ = 0;
        done_painter();
    }
    if (!poly_.empty()) {
        finish_poly(false);
    }
    if (tool_ == T_CUT && button_)
        host_->tools_marquee(Rect());
    if (preview_) {
        retract();
        discard_redo();
    }
    button_ = 0;
    curve_ = 0;
    return any;
}

/* ---- selecting --------------------------------------------------------- */

void Tools::select_press(int x, int y, int button, bool shift, bool ctrl, bool double_click)
{
    Picture* pic = host_->tools_picture();
    if (tool_ == T_LASSO && lasso_click_) {
        /* The polygon lasso: a corner, or the first one again (or a
         * double click) to close it. */
        int n = poly_.size() / 2;
        bool closes = n >= 3 && abs(x - poly_[0]) <= near_ && abs(y - poly_[1]) <= near_;
        if (closes || (double_click && n >= 3)) {
            select_done(x, y);
            return;
        }
        if (x != poly_[n * 2 - 2] || y != poly_[n * 2 - 1]) {
            poly_.push_back(x);
            poly_.push_back(y);
        }
        show_select_path(x, y);
        return;
    }
    if (button_ || (button != 1 && button != 3))
        return;
    const Mask* sel = host_->tools_selection();
    bool plain = !shift && !ctrl && button == 1;
    if (float_) {
        if (plain && sel && sel->at(x, y)) {
            /* The floating pixels again. */
            button_ = button;
            moving_ = true;
            grab_x_ = x - mdx_;
            grab_y_ = y - mdy_;
        } else {
            /* A click outside puts them down. */
            drop();
        }
        return;
    }
    if (plain && sel && sel->at(x, y)) {
        lift();
        if (float_) {
            button_ = button;
            moving_ = true;
            grab_x_ = x;
            grab_y_ = y;
        }
        return;
    }
    by_colour_ = tool_ == T_WAND && ctrl;
    if (button == 3)
        sel_op_ = SEL_SUBTRACT;
    else if (tool_ == T_WAND)
        sel_op_ = shift ? SEL_ADD : SEL_REPLACE;
    else
        sel_op_ = shift && ctrl ? SEL_INTERSECT : shift ? SEL_ADD : ctrl ? SEL_SUBTRACT
                                                                        : SEL_REPLACE;
    ax_ = x;
    ay_ = y;
    if (tool_ == T_WAND) {
        Mask m;
        if (!m.create(pic->width(), pic->height()))
            return;
        const PaintState& st = host_->tools_state();
        if (x >= 0 && y >= 0 && x < pic->width() && y < pic->height())
            mask_similar(&m, *pic, st.fill.from_shown ? 0 : pic->cur(), x, y, st.fill.tolerance,
                         !by_colour_);
        host_->tools_select(m, sel_op_);
        return;
    }
    button_ = button;
    lasso_click_ = false;
    poly_.clear();
    if (tool_ == T_LASSO) {
        poly_.push_back(x);
        poly_.push_back(y);
    }
    show_select_path(x, y);
}

/* The shape so far, as an outline. */
void Tools::show_select_path(int x, int y)
{
    lx_ = x;
    ly_ = y;
    switch (tool_) {
    case T_SEL_RECT:
        host_->tools_marquee(corners(ax_, ay_, x, y));
        break;
    case T_SEL_ELLIPSE: {
        enum { k_n = 64 };
        int xy[k_n * 2];
        int rx = abs(x - ax_), ry = abs(y - ay_);
        for (int i = 0; i < k_n; i++) {
            double a = i * 6.283185307179586 / k_n;
            xy[i * 2] = ax_ + (int)floor(rx * cos(a) + 0.5);
            xy[i * 2 + 1] = ay_ + (int)floor(ry * sin(a) + 0.5);
        }
        host_->tools_path(xy, k_n, true);
        break;
    }
    case T_LASSO: {
        int n = poly_.size() / 2;
        int* xy = (int*)malloc(sizeof(int) * (size_t)(n + 1) * 2);
        if (!xy)
            break;
        for (int i = 0; i < n * 2; i++)
            xy[i] = poly_[i];
        int m = n;
        if (lasso_click_) {
            /* The side to the pointer. */
            xy[n * 2] = x;
            xy[n * 2 + 1] = y;
            m++;
        }
        host_->tools_path(xy, m, !lasso_click_ || m >= 3);
        free(xy);
        break;
    }
    default:
        break;
    }
}

void Tools::select_done(int x, int y)
{
    Picture* pic = host_->tools_picture();
    host_->tools_marquee(Rect());
    host_->tools_path(0, 0, false);
    Mask m;
    if (!pic || !m.create(pic->width(), pic->height())) {
        poly_.clear();
        lasso_click_ = false;
        return;
    }
    bool click = x == ax_ && y == ay_;
    switch (tool_) {
    case T_SEL_RECT:
        /* A click with nothing dragged selects nothing. */
        if (!click || sel_op_ != SEL_REPLACE)
            mask_rect(&m, corners(ax_, ay_, x, y));
        break;
    case T_SEL_ELLIPSE:
        if (!click || sel_op_ != SEL_REPLACE)
            mask_ellipse(&m, ax_, ay_, abs(x - ax_), abs(y - ay_));
        break;
    case T_LASSO: {
        int n = poly_.size() / 2;
        if (n >= 3) {
            int* xy = (int*)malloc(sizeof(int) * (size_t)n * 2);
            if (xy) {
                for (int i = 0; i < n * 2; i++)
                    xy[i] = poly_[i];
                mask_polygon(&m, xy, n);
                free(xy);
            }
        }
        poly_.clear();
        lasso_click_ = false;
        break;
    }
    default:
        break;
    }
    host_->tools_select(m, sel_op_);
}

/* ---- moving the selection's pixels ----------------------------------- */

void Tools::lift()
{
    Picture* pic = host_->tools_picture();
    const Mask* sel = host_->tools_selection();
    if (!pic || !sel || pic->cur()->locked)
        return;
    Rect b = sel->bounds();
    b.clip(pic->bounds());
    Brush* f = new Brush;
    if (b.empty() || !lifted_.copy(*sel) || !f->cut(*pic, pic->cur(), b, sel)) {
        delete f;
        return;
    }
    float_ = f;
    fx_ = b.x;
    fy_ = b.y;
    mdx_ = mdy_ = 0;
    /* What it leaves: BG on the bottom layer, as a cut with the right
     * button does; clear on the layers above. */
    hole_bg_ = pic->current() == 0;
    preview_ = 0;
}

/* The picture with the pixels moved: one undo step, taken back at the
 * next move. */
void Tools::preview_move()
{
    Picture* pic = host_->tools_picture();
    if (!pic || !float_)
        return;
    retract();
    if (mdx_ == 0 && mdy_ == 0)
        return;
    PaintState ps = host_->tools_state();
    ps.selection = 0;
    unsigned before = pic->undo.top();
    Painter p(*pic, ps, false);
    p.begin("Move");
    p.erase_mask(lifted_, hole_bg_ ? &ps.bg : 0);
    p.stamp(*float_, fx_ + mdx_, fy_ + mdy_);
    p.end();
    host_->tools_damage(p.dirty());
    unsigned now = pic->undo.top();
    preview_ = now != before ? now : 0;
}

void Tools::nudge(int dx, int dy)
{
    if (!float_)
        return;
    host_->tools_moved(dx, dy);
    mdx_ += dx;
    mdy_ += dy;
    preview_move();
}

void Tools::drop()
{
    if (!float_)
        return;
    if (preview_)
        host_->tools_move_done(preview_, mdx_, mdy_);
    keep();
    unfloat();
}

void Tools::unfloat()
{
    delete float_;
    float_ = 0;
    moving_ = false;
    button_ = 0;
    mdx_ = mdy_ = 0;
}

} /* namespace ttrp */
