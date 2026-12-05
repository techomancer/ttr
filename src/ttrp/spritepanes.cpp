/* The Sheet and Preview panes (spritepanes.h). */
#include "spritepanes.h"
#include "picture.h"
#include "ui.h"
#include "xcolors.h"

#include <stdio.h>

namespace ttrp {

namespace {

/* The zooms a pane shows a picture at, largest first. */
const int k_fit[][2] = { { 16, 1 }, { 12, 1 }, { 8, 1 }, { 6, 1 }, { 5, 1 }, { 4, 1 },
                         { 3, 1 },  { 2, 1 },  { 1, 1 }, { 1, 2 }, { 1, 3 }, { 1, 4 },
                         { 1, 6 },  { 1, 8 },  { 1, 12 }, { 1, 16 }, { 1, 24 }, { 1, 32 } };
const int k_nfit = (int)(sizeof(k_fit) / sizeof(k_fit[0]));

/* The largest zoom that fits w x h in box, placed in its middle. */
ViewGeom fit_geom(const Rect& box, const Rect& what)
{
    ViewGeom g;
    g.area = box;
    int i = 0;
    while (i < k_nfit - 1 && (floor_div(what.w * k_fit[i][0], k_fit[i][1]) > box.w ||
                              floor_div(what.h * k_fit[i][0], k_fit[i][1]) > box.h))
        i++;
    g.num = k_fit[i][0];
    g.den = k_fit[i][1];
    g.ox = (box.w - floor_div(what.w * g.num, g.den)) / 2 - floor_div(what.x * g.num, g.den);
    g.oy = (box.h - floor_div(what.h * g.num, g.den)) / 2 - floor_div(what.y * g.num, g.den);
    return g;
}

void preview_cb(XtPointer client, XtIntervalId*)
{
    ((PreviewPane*)client)->tick();
}

} /* namespace */

/* ---- Sheet ---------------------------------------------------------------- */

SheetPane::SheetPane(ViewColors& vc, UiHost* host) : UiPane(vc, host), pic_(0), sv_(0)
{
}

void SheetPane::set_page(const Picture* p, const SpriteView* s)
{
    pic_ = p;
    sv_ = s;
    damage();
}

Rect SheetPane::body() const
{
    Rect b(r_.x + 3 * u_, r_.y + (k_pane_head_h + 3) * u_, r_.w - 6 * u_,
           r_.h - (k_pane_head_h + 6) * u_);
    if (b.w < 0)
        b.w = 0;
    if (b.h < 0)
        b.h = 0;
    return b;
}

ViewGeom SheetPane::geom() const
{
    return fit_geom(body(), pic_->bounds());
}

void SheetPane::draw(tw::ClientImage* frame, const Rect& wr, int level)
{
    if (!begin_part(frame, r_, wr, level))
        return;
    draw_head("Sheet");
    Rect b = body();
    fill(b, ov(OV_UI_DARK));
    if (pic_ && level >= 16) {
        ViewGeom g = geom();
        Rect pw = g.to_win(pic_->bounds());
        pw.clip(clip_);
        const Grid* grid = 0;
        if (pic_->grid.on() && floor_div(pic_->grid.w * g.num, g.den) >= 4 &&
            floor_div(pic_->grid.h * g.num, g.den) >= 4)
            grid = &pic_->grid;
        render(*pic_, vc_, g, pw, grid, frame);
        if (pic_->grid.on() && sv_) {
            Rect c = g.to_win(pic_->grid.cell(sv_->col, sv_->row));
            Rect o(c.x - u_, c.y - u_, c.w + 2 * u_, c.h + 2 * u_);
            outline(o, ov(OV_UI_ACC));
        }
    }
    if (pic_ && !pic_->grid.on())
        text(b.x + 2 * u_, b.y + 2 * u_, "No grid:", ov(OV_UI_LIGHT));
    if (pic_ && !pic_->grid.on())
        text(b.x + 2 * u_, b.y + 12 * u_, "Sprite > Grid", ov(OV_UI_LIGHT));
    end_part();
}

bool SheetPane::input(XEvent* ev)
{
    if (ev->type != ButtonPress)
        return true;
    int x = ev->xbutton.x, y = ev->xbutton.y, b = ev->xbutton.button;
    if (close_box().contains(x, y)) {
        host_->sprite_pane(PANE_SHEET, false);
        return true;
    }
    if (!pic_ || (b != 1 && b != 3) || !body().contains(x, y))
        return true;
    ViewGeom g = geom();
    int c, r;
    if (pic_->grid.cell_at(g.to_pic_x(x), g.to_pic_y(y), &c, &r) &&
        c < pic_->grid.cols(pic_->width()) && r < pic_->grid.rows(pic_->height()))
        host_->sheet_cell(c, r, b);
    return true;
}

/* ---- Preview --------------------------------------------------------------- */

#define R(X, Y, W, H) Rect(r_.x + (X) * u_, r_.y + (Y) * u_, (W) * u_, (H) * u_)

PreviewPane::PreviewPane(ViewColors& vc, UiHost* host, Widget timer_widget)
    : UiPane(vc, host), tw_(timer_widget), timer_(0), pic_(0), sv_(0), shown_(false),
      playing_(true), frame_i_(0), dir_(1)
{
}

PreviewPane::~PreviewPane()
{
    timer(false);
}

int PreviewPane::height()
{
    return 146;
}

void PreviewPane::set_page(const Picture* p, SpriteView* s)
{
    pic_ = p;
    sv_ = s;
    restart();
}

void PreviewPane::show(bool on)
{
    shown_ = on;
    restart();
}

int PreviewPane::ncells() const
{
    if (!pic_)
        return 0;
    return pic_->grid.cols(pic_->width()) * pic_->grid.rows(pic_->height());
}

int PreviewPane::first() const
{
    int n = ncells();
    int f = sv_ ? sv_->from : 0;
    return f < 0 ? 0 : f >= n ? (n > 0 ? n - 1 : 0) : f;
}

int PreviewPane::last() const
{
    int n = ncells();
    int t = sv_ ? sv_->to : -1;
    if (t < 0 || t >= n)
        t = n - 1;
    return t < first() ? first() : t;
}

void PreviewPane::restart()
{
    frame_i_ = first();
    dir_ = 1;
    timer(shown_ && playing_ && ncells() > 0);
    damage();
}

void PreviewPane::timer(bool on)
{
    if (timer_) {
        XtRemoveTimeOut(timer_);
        timer_ = 0;
    }
    if (!on || !tw_)
        return;
    int fps = sv_ && sv_->fps > 0 ? sv_->fps : 8;
    timer_ = XtAppAddTimeOut(XtWidgetToApplicationContext(tw_), (unsigned long)(1000 / fps),
                             preview_cb, this);
}

void PreviewPane::tick()
{
    timer_ = 0;
    int a = first(), b = last();
    if (b > a) {
        if (sv_ && sv_->bounce) {
            if (frame_i_ + dir_ > b || frame_i_ + dir_ < a)
                dir_ = -dir_;
            frame_i_ += dir_;
        } else {
            frame_i_ = frame_i_ >= b ? a : frame_i_ + 1;
        }
    } else {
        frame_i_ = a;
    }
    if (frame_i_ < a || frame_i_ > b)
        frame_i_ = a;
    host_->ui_damage(anim());
    host_->ui_damage(R(64, 132, k_pane_w - 66, 10));
    host_->ui_flush();
    timer(shown_ && playing_);
}

Rect PreviewPane::anim() const
{
    return R(3, k_pane_head_h + 3, k_pane_w - 6, 90);
}

Rect PreviewPane::button(int b) const
{
    switch (b) {
    case B_FROM_DOWN: return R(27, 108, 9, 9);
    case B_FROM_UP: return R(56, 108, 9, 9);
    case B_TO_DOWN: return R(81, 108, 9, 9);
    case B_TO_UP: return R(110, 108, 9, 9);
    case B_FPS_DOWN: return R(27, 120, 9, 9);
    case B_FPS_UP: return R(56, 120, 9, 9);
    case B_BOUNCE: return R(68, 119, 51, 11);
    default: return R(3, 132, 56, 11);
    }
}

void PreviewPane::draw(tw::ClientImage* frame, const Rect& wr, int level)
{
    if (!begin_part(frame, r_, wr, level))
        return;
    draw_head("Preview");
    unsigned long ink = ov(OV_UI_INK);
    Rect a = anim();
    fill(a, ov(OV_UI_DARK));
    int n = ncells();
    if (pic_ && n > 0 && level >= 16 && visible(a)) {
        const Grid& g = pic_->grid;
        int cols = g.cols(pic_->width());
        Rect c = g.cell(frame_i_ % cols, frame_i_ / cols);
        ViewGeom vg = fit_geom(a, c);
        Rect cw = vg.to_win(c);
        cw.clip(clip_);
        render(*pic_, vc_, vg, cw, 0, frame);
    } else if (pic_ && n == 0) {
        text(a.x + 2 * u_, a.y + 2 * u_, "No grid:", ov(OV_UI_LIGHT));
        text(a.x + 2 * u_, a.y + 12 * u_, "Sprite > Grid", ov(OV_UI_LIGHT));
    }
    char v[32];
    text(r_.x + 3 * u_, r_.y + 109 * u_, "From", ink);
    text(r_.x + 68 * u_, r_.y + 109 * u_, "To", ink);
    text(r_.x + 3 * u_, r_.y + 121 * u_, "FPS", ink);
    static const char* const k_signs[B_BOUNCE] = { "-", "+", "-", "+", "-", "+" };
    for (int b = 0; b < B_BOUNCE; b++)
        draw_button(button(b), k_signs[b], false, n == 0);
    sprintf(v, "%d", first() + 1);
    text(r_.x + 38 * u_, r_.y + 109 * u_, v, ink);
    sprintf(v, "%d", last() + 1);
    text(r_.x + 92 * u_, r_.y + 109 * u_, v, ink);
    sprintf(v, "%d", sv_ ? sv_->fps : 8);
    text(r_.x + 38 * u_, r_.y + 121 * u_, v, ink);
    draw_button(button(B_BOUNCE), sv_ && sv_->bounce ? "Bounce" : "Loop", false, false);
    draw_button(button(B_PLAY), playing_ ? "Stop" : "Play", playing_, false);
    if (n > 0) {
        sprintf(v, "%d/%d", frame_i_ + 1, n);
        text(r_.x + 66 * u_, r_.y + 133 * u_, v, ink);
    }
    end_part();
}

bool PreviewPane::input(XEvent* ev)
{
    if (ev->type != ButtonPress)
        return true;
    int x = ev->xbutton.x, y = ev->xbutton.y;
    if (close_box().contains(x, y)) {
        host_->sprite_pane(PANE_PREVIEW, false);
        return true;
    }
    if (!sv_)
        return true;
    int n = ncells();
    int k;
    for (k = 0; k < B_COUNT; k++)
        if (button(k).contains(x, y))
            break;
    switch (k) {
    case B_FROM_DOWN: sv_->from = first() > 0 ? first() - 1 : 0; break;
    case B_FROM_UP:
        sv_->from = first() + 1 < n ? first() + 1 : first();
        if (sv_->to >= 0 && sv_->to < sv_->from)
            sv_->to = sv_->from;
        break;
    case B_TO_DOWN: sv_->to = last() > first() ? last() - 1 : first(); break;
    case B_TO_UP: sv_->to = last() + 1 < n ? last() + 1 : -1; break;
    case B_FPS_DOWN: sv_->fps = sv_->fps > 1 ? sv_->fps - 1 : 1; break;
    case B_FPS_UP: sv_->fps = sv_->fps < 60 ? sv_->fps + 1 : 60; break;
    case B_BOUNCE: sv_->bounce = !sv_->bounce; break;
    case B_PLAY:
        /* Stopped on the frame shown; played on from it. */
        playing_ = !playing_;
        timer(shown_ && playing_ && n > 0);
        damage();
        host_->ui_flush();
        return true;
    default: return true;
    }
    restart();
    host_->ui_flush();
    return true;
}

} /* namespace ttrp */
