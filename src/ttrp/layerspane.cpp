/* The Layers pane (layerspane.h). */
#include "layerspane.h"
#include "picture.h"
#include "ui.h"
#include "uifont.h"
#include "xcolors.h"

#include <stdio.h>
#include <string.h>

namespace ttrp {

namespace {

/* The layout, in UI pixels from the pane's top left. */
const int k_w = 124;
const int k_head_h = 11;
const int k_list_y = 65;
const int k_row_h = 20;
const int k_name_x = 42;

const char* const k_cross[7] = { ".......", ".#...#.", "..#.#..", "...#...", "..#.#..",
                                 ".#...#.", "......." };
const char* const k_eye[7] = { ".......", "..###..", ".#...#.", "#..#..#", ".#...#.",
                               "..###..", "......." };
const char* const k_locked[7] = { "..###..", ".#...#.", ".#...#.", "#######", "###.###",
                                  "###.###", "#######" };
const char* const k_unlocked[7] = { "..###..", ".#...#.", ".....#.", "#######", "#.....#",
                                    "#.....#", "#######" };

const char* const k_labels[LB_COUNT] = { "New", "Copy", "Del", "Merge", "Up", "Down" };

} /* namespace */

LayersPane::LayersPane(ViewColors& vc, UiHost* host)
    : UiPaint(vc), host_(host), pic_(0), scroll_(0), drag_(D_NONE), drag_layer_(0), grab_y_(0),
      moved_(false), drop_(-1), last_click_(0), last_layer_(-1)
{
}

int LayersPane::width()
{
    return k_w;
}

void LayersPane::set_style(int u, bool bevels)
{
    u_ = u;
    bevels_ = bevels;
}

void LayersPane::place(const Rect& r)
{
    r_ = r;
    scroll(0);
}

void LayersPane::set_picture(const Picture* p)
{
    if (p != pic_)
        scroll_ = 0;
    pic_ = p;
    changed();
}

void LayersPane::changed()
{
    if (!pic_)
        return;
    /* Keep the current layer in sight. */
    int k = pic_->nlayers() - 1 - pic_->current() - scroll_;
    int rows = rows_shown();
    if (k < 0)
        scroll_ += k;
    else if (rows > 0 && k >= rows)
        scroll_ += k - rows + 1;
    scroll(0);
    damage();
}

void LayersPane::damage()
{
    host_->ui_damage(r_);
}

/* ---- layout ------------------------------------------------------------- */

#define R(X, Y, W, H) Rect(r_.x + (X) * u_, r_.y + (Y) * u_, (W) * u_, (H) * u_)

Rect LayersPane::close_box() const
{
    return R(k_w - 11, 1, 9, 9);
}

Rect LayersPane::opacity() const
{
    return R(3, 14, k_w - 34, 8);
}

Rect LayersPane::combine() const
{
    return R(3, 25, 66, 11);
}

Rect LayersPane::lock_alpha() const
{
    return R(71, 25, k_w - 74, 11);
}

Rect LayersPane::button(int b) const
{
    int bw = (k_w - 8) / 3;
    return R(3 + (b % 3) * (bw + 1), 38 + (b / 3) * 12, bw, 11);
}

Rect LayersPane::list() const
{
    Rect l = R(2, k_list_y, k_w - 4, 0);
    l.h = r_.y + r_.h - 2 * u_ - l.y;
    if (l.h < 0)
        l.h = 0;
    return l;
}

int LayersPane::rows_shown() const
{
    return list().h / (k_row_h * u_);
}

Rect LayersPane::row(int k) const
{
    Rect l = list();
    return Rect(l.x, l.y + k * k_row_h * u_, l.w, k_row_h * u_);
}

Rect LayersPane::eye(int k) const
{
    Rect r = row(k);
    return Rect(r.x + 2 * u_, r.y + 6 * u_, 9 * u_, 9 * u_);
}

Rect LayersPane::lock(int k) const
{
    Rect r = row(k);
    return Rect(r.x + r.w - 11 * u_, r.y + 6 * u_, 9 * u_, 9 * u_);
}

Rect LayersPane::thumb(int k) const
{
    Rect r = row(k);
    return Rect(r.x + 13 * u_, r.y + u_, 26 * u_, 18 * u_);
}

int LayersPane::layer_of_row(int k) const
{
    if (!pic_)
        return -1;
    int i = pic_->nlayers() - 1 - scroll_ - k;
    return k >= 0 && k < rows_shown() && i >= 0 ? i : -1;
}

int LayersPane::row_at(int y) const
{
    Rect l = list();
    if (y < l.y || y >= l.y + l.h)
        return -1;
    return (y - l.y) / (k_row_h * u_);
}

int LayersPane::gap_at(int y) const
{
    Rect l = list();
    int rh = k_row_h * u_;
    int g = (y - l.y + rh / 2) / rh;
    int n = pic_ ? pic_->nlayers() - scroll_ : 0;
    int rows = rows_shown();
    if (n > rows)
        n = rows;
    return g < 0 ? 0 : g > n ? n : g;
}

int LayersPane::drop_index(int gap, int from) const
{
    /* Just above the layer of row 'gap' (-1 past the bottom one). */
    int below = pic_->nlayers() - 1 - scroll_ - gap;
    return from > below ? below + 1 : below;
}

void LayersPane::scroll(int d)
{
    int n = pic_ ? pic_->nlayers() : 0;
    int most = n - rows_shown();
    if (most < 0)
        most = 0;
    int s = scroll_ + d;
    s = s < 0 ? 0 : s > most ? most : s;
    if (s != scroll_) {
        scroll_ = s;
        damage();
    }
}

#undef R

/* ---- input -------------------------------------------------------------- */

void LayersPane::opacity_to(int x, bool commit)
{
    Rect t = opacity();
    int v = t.w > 1 ? ((x - t.x) * 255 + (t.w - 1) / 2) / (t.w - 1) : 255;
    v = v < 0 ? 0 : v > 255 ? 255 : v;
    host_->layer_set(pic_->current(), LP_OPACITY, v, commit);
    damage();
}

bool LayersPane::input(XEvent* ev)
{
    if (!pic_)
        return true;
    switch (ev->type) {
    case ButtonPress: {
        int x = ev->xbutton.x, y = ev->xbutton.y, b = ev->xbutton.button;
        if (b == 4 || b == 5) {
            scroll(b == 4 ? -1 : 1);
            host_->ui_flush();
            return true;
        }
        if (b != 1 && b != 3)
            return true;
        const Layer* cur = pic_->cur();
        int ci = pic_->current();
        if (close_box().contains(x, y)) {
            host_->layers_pane(false);
            return true;
        }
        if (opacity().contains(x, y) && b == 1) {
            drag_ = D_OPACITY;
            opacity_to(x, false);
            host_->ui_flush();
            return true;
        }
        if (combine().contains(x, y) && pic_->mode() == MODE_RGB) {
            int c = (cur->combine() + (b == 1 ? 1 : COMBINE_COUNT - 1)) % COMBINE_COUNT;
            host_->layer_set(ci, LP_COMBINE, c, true);
            return true;
        }
        if (lock_alpha().contains(x, y)) {
            host_->layer_set(ci, LP_LOCK_ALPHA, !cur->lock_alpha, true);
            return true;
        }
        for (int k = 0; k < LB_COUNT; k++)
            if (button(k).contains(x, y)) {
                host_->layer_button(k);
                return true;
            }
        int k = row_at(y);
        int i = layer_of_row(k);
        if (i < 0)
            return true;
        const Layer* l = pic_->layer(i);
        if (eye(k).contains(x, y)) {
            host_->layer_set(i, LP_VISIBLE, !l->visible, true);
            return true;
        }
        if (lock(k).contains(x, y)) {
            host_->layer_set(i, LP_LOCKED, !l->locked, true);
            return true;
        }
        bool dbl = i == last_layer_ && ev->xbutton.time - last_click_ < 400;
        last_click_ = ev->xbutton.time;
        last_layer_ = i;
        if (i != ci)
            host_->layer_select(i);
        if (dbl && b == 1 && x >= row(k).x + k_name_x * u_) {
            last_layer_ = -1;
            host_->layer_rename(i);
            return true;
        }
        if (b == 1) {
            drag_ = D_ROW;
            drag_layer_ = i;
            grab_y_ = y;
            moved_ = false;
            drop_ = -1;
        }
        return true;
    }
    case MotionNotify: {
        int x = ev->xmotion.x, y = ev->xmotion.y;
        if (drag_ == D_OPACITY) {
            opacity_to(x, false);
            host_->ui_flush();
        } else if (drag_ == D_ROW) {
            if (y - grab_y_ > 3 * u_ || grab_y_ - y > 3 * u_)
                moved_ = true;
            if (moved_) {
                /* Near the list's ends it scrolls. */
                Rect l = list();
                if (y < l.y)
                    scroll(-1);
                else if (y >= l.y + l.h)
                    scroll(1);
                int g = gap_at(y);
                if (g != drop_) {
                    drop_ = g;
                    damage();
                    host_->ui_flush();
                }
            }
        }
        return true;
    }
    case ButtonRelease: {
        Drag d = drag_;
        drag_ = D_NONE;
        if (d == D_OPACITY) {
            opacity_to(ev->xbutton.x, true);
        } else if (d == D_ROW && moved_ && drop_ >= 0) {
            int to = drop_index(drop_, drag_layer_);
            drop_ = -1;
            damage();
            if (to != drag_layer_ && to >= 0 && to < pic_->nlayers())
                host_->layer_move(drag_layer_, to);
            else
                host_->ui_flush();
        }
        moved_ = false;
        drop_ = -1;
        return true;
    }
    default:
        return false;
    }
}

/* ---- drawing ------------------------------------------------------------ */

void LayersPane::draw(tw::ClientImage* frame, const Rect& wr, int level)
{
    if (!begin_part(frame, r_, wr, level))
        return;
    draw_all();
    end_part();
}

void LayersPane::draw_button(const Rect& r, const char* label, bool on, bool dim)
{
    if (!visible(r))
        return;
    fill(r, ov(on ? OV_UI_ACC : OV_UI_FACE));
    bevel(r, on);
    if (label)
        text(r.x + (r.w - ui_text_w(label) * u_) / 2, r.y + u_, label,
             ov(on ? OV_UI_ACC_INK : dim ? OV_UI_DIM : OV_UI_INK));
}

void LayersPane::draw_all()
{
    fill(r_, ov(OV_UI_FACE));
    fill(Rect(r_.x, r_.y, u_, r_.h), ov(OV_UI_DARK));
    fill(Rect(r_.x + r_.w - u_, r_.y, u_, r_.h), ov(OV_UI_DARK));
    unsigned long ink = ov(OV_UI_INK), dim = ov(OV_UI_DIM);
    text(r_.x + 3 * u_, r_.y + u_, "Layers", ink);
    Rect cb = close_box();
    draw_button(cb, 0, false, false);
    mini(k_cross, cb.x + u_, cb.y + u_, ink);
    fill(Rect(r_.x, r_.y + k_head_h * u_, r_.w, u_), ov(OV_UI_DARK));
    if (!pic_)
        return;
    const Layer* cur = pic_->cur();
    int n = pic_->nlayers(), ci = pic_->current();

    /* The current layer's opacity, combine method and alpha lock. */
    Rect t = opacity();
    if (visible(Rect(t.x, t.y - u_, r_.w, t.h + 2 * u_))) {
        fill(t, ov(OV_UI_LIGHT));
        int fw = (t.w - 2 * u_) * cur->opacity / 255;
        fill(Rect(t.x + u_, t.y + u_, fw, t.h - 2 * u_), ov(OV_UI_ACC));
        bevel(t, true);
        char v[16];
        sprintf(v, "%d%%", (cur->opacity * 100 + 127) / 255);
        text(t.x + t.w + 3 * u_, t.y - u_, v, ink);
    }
    if (pic_->mode() == MODE_RGB)
        draw_button(combine(), combine_label(cur->combine()), false, false);
    else if (visible(combine()))
        text(combine().x + u_, combine().y + u_,
             cur->opacity < 255 ? "Screen door" : "Opaque", dim);
    draw_button(lock_alpha(), "Lock A", cur->lock_alpha, false);
    for (int b = 0; b < LB_COUNT; b++) {
        bool off = (b == LB_DEL && n < 2) || (b == LB_MERGE && ci == 0) ||
                   (b == LB_RAISE && ci == n - 1) || (b == LB_LOWER && ci == 0);
        draw_button(button(b), k_labels[b], false, off);
    }
    fill(Rect(r_.x, r_.y + (k_list_y - 2) * u_, r_.w, u_), ov(OV_UI_DARK));

    /* The layers, top first. */
    int rows = rows_shown();
    for (int k = 0; k < rows; k++)
        if (layer_of_row(k) >= 0)
            draw_row(k);
    if (drag_ == D_ROW && moved_ && drop_ >= 0) {
        Rect l = list();
        fill(Rect(l.x, l.y + drop_ * k_row_h * u_ - u_, l.w, 2 * u_), ov(OV_UI_ACC));
    }
    /* More above or below: a mark at the list's edge. */
    if (scroll_ > 0)
        fill(Rect(r_.x + r_.w / 2 - 4 * u_, list().y, 8 * u_, u_), ink);
    if (n - scroll_ > rows)
        fill(Rect(r_.x + r_.w / 2 - 4 * u_, list().y + rows * k_row_h * u_, 8 * u_, u_), ink);
}

void LayersPane::draw_row(int k)
{
    Rect rr = row(k);
    if (!visible(rr))
        return;
    int i = layer_of_row(k);
    const Layer* l = pic_->layer(i);
    bool cur = i == pic_->current();
    unsigned long ink = ov(cur ? OV_UI_ACC_INK : OV_UI_INK);
    unsigned long dim = ov(cur ? OV_UI_ACC_INK : OV_UI_DIM);
    fill(rr, ov(cur ? OV_UI_ACC : OV_UI_FACE));
    fill(Rect(rr.x, rr.y + rr.h - u_, rr.w, u_), ov(OV_UI_DARK));

    Rect e = eye(k);
    outline(e, l->visible ? ink : dim);
    if (l->visible)
        mini(k_eye, e.x + u_, e.y + u_, ink);
    Rect th = thumb(k);
    draw_thumb(th, i);
    outline(th, ink);

    int chars = (rr.w - (k_name_x + 11) * u_) / (k_ui_font_w * u_);
    char s[64];
    snprintf(s, sizeof(s), "%.*s", chars > 0 ? (chars < 63 ? chars : 63) : 0, l->name);
    text(rr.x + k_name_x * u_, rr.y + u_, s, l->visible ? ink : dim);
    char info[48];
    int pc = (l->opacity * 100 + 127) / 255;
    if (pic_->mode() == MODE_RGB)
        snprintf(info, sizeof(info), "%d%% %s%s", pc, combine_label(l->combine()),
                 l->lock_alpha ? " A" : "");
    else
        snprintf(info, sizeof(info), "%d%%%s", pc, l->lock_alpha ? " A" : "");
    if ((int)strlen(info) > chars && chars >= 0)
        info[chars] = 0;
    text(rr.x + k_name_x * u_, rr.y + 10 * u_, info, dim);
    Rect lk = lock(k);
    mini(l->locked ? k_locked : k_unlocked, lk.x + u_, lk.y + u_, l->locked ? ink : dim);
}

/* The layer by itself, fitted in r (inside its outline), over the
 * checkerboard. */
void LayersPane::draw_thumb(const Rect& r0, int li)
{
    Rect r(r0.x + u_, r0.y + u_, r0.w - 2 * u_, r0.h - 2 * u_);
    fill(r, ov(OV_UI_DARK));
    const Layer* l = pic_->layer(li);
    int w = l->width(), h = l->height();
    if (w <= 0 || h <= 0)
        return;
    /* The scale as a fraction tw / w, the same both ways. */
    int tw = r.w, th = (int)((long)h * r.w / w);
    if (th > r.h) {
        th = r.h;
        tw = (int)((long)w * r.h / h);
    }
    if (tw < 1)
        tw = 1;
    if (th < 1)
        th = 1;
    Rect t(r.x + (r.w - tw) / 2, r.y + (r.h - th) / 2, tw, th);
    Rect v = t;
    v.clip(clip_);
    if (v.empty())
        return;
    const ti::Palette& pal = pic_->colors.pal;
    bool indexed = pic_->mode() == MODE_INDEXED;
    for (int y = v.y; y < v.y + v.h; y++) {
        int sy = (int)((long)(y - t.y) * h / th);
        for (int x = v.x; x < v.x + v.w; x++) {
            int sx = (int)((long)(x - t.x) * w / tw);
            const unsigned char* p = l->at(sx, sy);
            if (indexed) {
                if (p[1] && (p[0] >= pal.n || pal.c[p[0]][3]))
                    px(x, y, vc_.index_pixel(p[0]));
                else
                    px(x, y, vc_.check_pixel(x, y));
            } else if (p[3] == 255 && vc_.exact_rgb()) {
                px(x, y, vc_.rgb_pixel(p[0], p[1], p[2], x, y));
            } else {
                fill_rgba(Rect(x, y, 1, 1), p);
            }
        }
    }
}

} /* namespace ttrp */
