/* The palette editor (paled.h). */
#include "paled.h"
#include "ui.h"
#include "uifont.h"
#include "xcolors.h"

#include <X11/keysym.h>
#include <X11/Xutil.h>

#include <ctype.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

namespace ttrp {

namespace {

/* The layout, in UI pixels from the box's top left. */
const int k_panel_w = 184, k_panel_h = 258;
const int k_picker_w = 92, k_picker_h = 95;
const int k_title_h = 11;
const int k_cell_w = 11, k_cell_h = 7;
const int k_slider_y = 142, k_slider_h = 11;

/* The close box's cross. */
const char* const k_cross[7] = { ".......", ".#...#.", "..#.#..", "...#...", "..#.#..",
                                 ".#...#.", "......." };

const char* const k_rgb_names[4] = { "R", "G", "B", "A" };
const char* const k_hsv_names[4] = { "H", "S", "V", "A" };

void rgb_to_hsv(const unsigned char* c, double* h, double* s, double* v)
{
    double r = c[0] / 255.0, g = c[1] / 255.0, b = c[2] / 255.0;
    double mx = r > g ? (r > b ? r : b) : (g > b ? g : b);
    double mn = r < g ? (r < b ? r : b) : (g < b ? g : b);
    double d = mx - mn;
    *v = mx;
    *s = mx > 0 ? d / mx : 0;
    if (d <= 0)
        return;     /* grey: the hue stays as it was */
    double hh;
    if (mx == r)
        hh = (g - b) / d;
    else if (mx == g)
        hh = 2 + (b - r) / d;
    else
        hh = 4 + (r - g) / d;
    hh /= 6;
    if (hh < 0)
        hh += 1;
    *h = hh;
}

void hsv_to_rgb(double h, double s, double v, unsigned char* out)
{
    double hh = (h - floor(h)) * 6;
    int i = (int)hh;
    double f = hh - i;
    double p = v * (1 - s), q = v * (1 - s * f), t = v * (1 - s * (1 - f));
    double r, g, b;
    switch (i % 6) {
    case 0: r = v, g = t, b = p; break;
    case 1: r = q, g = v, b = p; break;
    case 2: r = p, g = v, b = t; break;
    case 3: r = p, g = q, b = v; break;
    case 4: r = t, g = p, b = v; break;
    default: r = v, g = p, b = q; break;
    }
    out[0] = (unsigned char)(r * 255 + 0.5);
    out[1] = (unsigned char)(g * 255 + 0.5);
    out[2] = (unsigned char)(b * 255 + 0.5);
}

double clamp01(double t)
{
    return t < 0 ? 0 : t > 1 ? 1 : t;
}

int entries(const Colors& c)
{
    return c.pal.n > 0 ? c.pal.n : 256;
}

/* A range's rate (16384: 60 steps a second) from the speed slider's
 * position, 0 to 1, and back: squared, so slow speeds are fine. */
int rate_of(double t)
{
    return (int)(clamp01(t) * clamp01(t) * 16384 + 0.5);
}

double rate_pos(int rate)
{
    return rate <= 0 ? 0 : sqrt(rate / 16384.0);
}

} /* namespace */

PalEditor::PalEditor(ViewColors& vc, UiHost* host)
    : UiPaint(vc), host_(host), kind_(K_NONE), mode_(MODE_INDEXED), cur_(0), lo_(0), hi_(0),
      colour_(false), fg_(true), h_(0), s_(0), v_(0), hsv_(false), x_(-1), y_(-1), panel_x_(-1),
      panel_y_(-1), W_(1),
      H_(1), drag_(D_NONE), drag_k_(0), grab_x_(0), grab_y_(0), focus_(-1), pressed_(false)
{
    memset(col_, 0, sizeof(col_));
    memset(orig_col_, 0, sizeof(orig_col_));
    buf_[0] = 0;
}

void PalEditor::set_style(int u, bool bevels)
{
    if (open())
        damage();
    u_ = u;
    bevels_ = bevels;
    if (open())
        damage();
}

void PalEditor::resize(int w, int h)
{
    W_ = w;
    H_ = h;
}

/* ---- layout ------------------------------------------------------------- */

Rect PalEditor::box() const
{
    int w = (kind_ == K_PICKER ? k_picker_w : k_panel_w) * u_;
    int h = (kind_ == K_PICKER ? k_picker_h : k_panel_h) * u_;
    return Rect(x_, y_, w, h);
}

#define R(X, Y, W, H) Rect(x_ + (X) * u_, y_ + (Y) * u_, (W) * u_, (H) * u_)

Rect PalEditor::title() const
{
    return R(0, 0, (kind_ == K_PICKER ? k_picker_w : k_panel_w), k_title_h);
}

Rect PalEditor::close_box() const
{
    return R((kind_ == K_PICKER ? k_picker_w : k_panel_w) - 11, 1, 9, 9);
}

Rect PalEditor::cell(int i) const
{
    return R(4 + (i % 16) * k_cell_w, 13 + (i / 16) * k_cell_h, k_cell_w - 1, k_cell_h - 1);
}

Rect PalEditor::slider(int k) const
{
    return R(12, k_slider_y + k * k_slider_h, 102, k_slider_h - 2);
}

Rect PalEditor::speed() const
{
    return R(36, 231, 78, 9);
}

Rect PalEditor::field() const
{
    if (kind_ == K_PICKER)
        return R(4, 13, 64, 64);
    return R(140, k_slider_y, 30, 4 * k_slider_h - 2);
}

Rect PalEditor::hue() const
{
    if (kind_ == K_PICKER)
        return R(71, 13, 7, 64);
    return R(173, k_slider_y, 7, 4 * k_slider_h - 2);
}

Rect PalEditor::alpha() const
{
    return R(81, 13, 7, 64);
}

Rect PalEditor::old_new() const
{
    return R(120, 128, 60, 11);
}

Rect PalEditor::text_box(int f) const
{
    if (kind_ == K_PICKER)
        return R(4, 80, 58, 11);
    return f == 0 ? R(4, 188, 58, 11) : R(66, 188, 114, 11);
}

Rect PalEditor::button(int b) const
{
    if (kind_ == K_PICKER)
        return b == B_OK ? R(64, 80, 24, 11) : b == B_CLOSE ? close_box() : Rect();
    switch (b) {
    case B_RGB: return R(4, 128, 22, 11);
    case B_HSV: return R(28, 128, 22, 11);
    case B_RAMP: return R(4, 202, 30, 11);
    case B_HSV_RAMP: return R(36, 202, 54, 11);
    case B_COPY: return R(92, 202, 30, 11);
    case B_SWAP: return R(124, 202, 30, 11);
    case B_SET_RANGE: return R(4, 216, 58, 11);
    case B_UNSET: return R(64, 216, 36, 11);
    case B_OFF: return R(108, 216, 24, 11);
    case B_BACK: return R(134, 216, 22, 11);
    case B_FWD: return R(158, 216, 22, 11);
    case B_CYCLE: return R(146, 230, 34, 11);
    case B_RESET: return R(4, 244, 36, 11);
    case B_CANCEL: return R(106, 244, 42, 11);
    case B_OK: return R(150, 244, 30, 11);
    case B_CLOSE: return close_box();
    default: return Rect();
    }
}

#undef R

const char* PalEditor::button_label(int b) const
{
    static const char* const labels[B_COUNT] = {
        "RGB", "HSV", "Ramp", "HSV Ramp", "Copy", "Swap", "Set Range", "Unset",
        "Off", "<<", ">>", "Cycle", "Reset", "Cancel", "OK", "x"
    };
    return labels[b];
}

/* ---- opening and closing ------------------------------------------------ */

void PalEditor::open_panel(Mode m, const Colors& c, int i)
{
    if (open())
        drop();
    kind_ = K_PANEL;
    mode_ = m;
    orig_ = work_ = c;
    colour_ = false;
    cur_ = lo_ = hi_ = i < 0 ? 0 : i > 255 ? 255 : i;
    focus_ = -1;
    drag_ = D_NONE;
    pressed_ = false;
    Rect b = box();
    x_ = panel_x_;
    y_ = panel_y_;
    if (x_ < 0 || x_ + b.w > W_ || y_ + b.h > H_) {
        x_ = (W_ - b.w) / 2;
        y_ = (H_ - b.h) / 2;
    }
    if (x_ < 0)
        x_ = 0;
    if (y_ < 0)
        y_ = 0;
    load_hsv();
    damage();
}

void PalEditor::open_picker(Mode m, const Colors& c, int i, bool fg, const unsigned char* rgba,
                            int x, int y)
{
    if (open())
        drop();
    kind_ = K_PICKER;
    mode_ = m;
    orig_ = work_ = c;
    colour_ = i < 0;
    fg_ = fg;
    cur_ = lo_ = hi_ = i < 0 ? 0 : i & 255;
    if (colour_) {
        memcpy(col_, rgba, 4);
        memcpy(orig_col_, rgba, 4);
    }
    focus_ = -1;
    drag_ = D_NONE;
    pressed_ = false;
    /* Beside the pointer, inside the window. */
    Rect b = box();
    x_ = x + 6 * u_;
    y_ = y - 6 * u_;
    if (x_ + b.w > W_)
        x_ = x - 6 * u_ - b.w;
    if (y_ + b.h > H_)
        y_ = H_ - b.h;
    if (x_ < 0)
        x_ = 0;
    if (y_ < 0)
        y_ = 0;
    load_hsv();
    damage();
}

void PalEditor::finish(bool ok)
{
    if (!open())
        return;
    if (colour_) {
        if (!ok)
            host_->colour_preview(fg_, orig_col_);
    } else if (!ok) {
        if (!same_colors(orig_, work_))
            host_->pal_preview(orig_);
    } else if (!same_colors(orig_, work_)) {
        host_->pal_commit(orig_);
    }
    drop();
    host_->ui_flush();
}

void PalEditor::drop()
{
    if (!open())
        return;
    damage();
    kind_ = K_NONE;
    focus_ = -1;
    drag_ = D_NONE;
    pressed_ = false;
}

/* ---- the colour --------------------------------------------------------- */

unsigned char* PalEditor::cur()
{
    return colour_ ? col_ : work_.pal.c[cur_];
}

void PalEditor::load_hsv()
{
    rgb_to_hsv(cur(), &h_, &s_, &v_);
}

void PalEditor::set_rgba(const unsigned char* c, bool keep_hsv)
{
    memcpy(cur(), c, 4);
    if (!keep_hsv)
        load_hsv();
    changed();
}

void PalEditor::set_hsv(double h, double s, double v)
{
    h_ = h - floor(h);
    s_ = clamp01(s);
    v_ = clamp01(v);
    hsv_to_rgb(h_, s_, v_, cur());
    changed();
}

void PalEditor::changed()
{
    if (colour_)
        host_->colour_preview(fg_, col_);
    else
        host_->pal_preview(work_);
    damage();
    host_->ui_flush();
}

void PalEditor::damage()
{
    host_->ui_damage(box());
}

/* ---- input -------------------------------------------------------------- */

bool PalEditor::covers(int wx, int wy) const
{
    return open() && box().contains(wx, wy);
}

bool PalEditor::input(XEvent* ev)
{
    if (!open())
        return false;
    switch (ev->type) {
    case KeyPress:
        return key(ev);
    case KeyRelease:
        return focus_ >= 0;
    case ButtonPress: {
        int x = ev->xbutton.x, y = ev->xbutton.y, b = ev->xbutton.button;
        if (!covers(x, y)) {
            /* A click elsewhere keeps what the picker made; the panel
             * stays open while you paint. */
            if (kind_ == K_PICKER) {
                finish(true);
                pressed_ = true;
                return true;
            }
            return false;
        }
        pressed_ = true;
        if (b == 4 || b == 5)
            return true;
        press_at(x, y, b, ev->xbutton.state, ev->xbutton.time);
        return true;
    }
    case MotionNotify:
        if (pressed_) {
            if (drag_ != D_NONE)
                drag_to(ev->xmotion.x, ev->xmotion.y);
            return true;
        }
        return covers(ev->xmotion.x, ev->xmotion.y);
    case ButtonRelease:
        if (pressed_) {
            pressed_ = false;
            drag_ = D_NONE;
            return true;
        }
        return false;
    default:
        return false;
    }
}

void PalEditor::press_at(int x, int y, int b, unsigned state, Time)
{
    drag_ = D_NONE;
    for (int f = 0; f < (kind_ == K_PICKER ? 1 : 2); f++)
        if (text_box(f).contains(x, y)) {
            if (b != 1)
                return;
            focus_ = f;
            const unsigned char* c = cur();
            if (f == 0) {
                if (c[3] == 255)
                    sprintf(buf_, "#%02X%02X%02X", c[0], c[1], c[2]);
                else
                    sprintf(buf_, "#%02X%02X%02X%02X", c[0], c[1], c[2], c[3]);
            } else {
                sprintf(buf_, "%d %d %d %d", c[0], c[1], c[2], c[3]);
            }
            damage();
            host_->ui_flush();
            return;
        }
    if (focus_ >= 0) {
        focus_ = -1;
        damage();
    }
    for (int k = 0; k < B_COUNT; k++)
        if (button(k).contains(x, y)) {
            if (b == 1)
                do_button(k);
            return;
        }
    if (title().contains(x, y)) {
        drag_ = D_MOVE;
        grab_x_ = x - x_;
        grab_y_ = y - y_;
        return;
    }
    if (b != 1 && !(kind_ == K_PANEL && b == 3))
        return;
    if (field().contains(x, y)) {
        drag_ = D_FIELD;
    } else if (hue().contains(x, y)) {
        drag_ = D_HUE;
    } else if (kind_ == K_PICKER && alpha().contains(x, y)) {
        drag_ = D_ALPHA;
    } else if (kind_ == K_PANEL && speed().contains(x, y)) {
        if (range() >= 0)
            drag_ = D_SPEED;
    } else if (kind_ == K_PANEL) {
        for (int k = 0; k < 4; k++) {
            Rect s = slider(k);
            if (Rect(s.x - 8 * u_, s.y, s.w + 8 * u_, s.h).contains(x, y)) {
                drag_ = D_SLIDER;
                drag_k_ = k;
                break;
            }
        }
        if (drag_ == D_NONE) {
            for (int i = 0; i < 256; i++) {
                Rect c = cell(i);
                if (!Rect(c.x, c.y, c.w + u_, c.h + u_).contains(x, y))
                    continue;
                int n = entries(work_);
                if (i >= n) {
                    /* Entries past the end are added (black). */
                    for (int k = n; k <= i; k++) {
                        unsigned char* e = work_.pal.c[k];
                        e[0] = e[1] = e[2] = 0;
                        e[3] = 255;
                    }
                    work_.pal.n = i + 1;
                    host_->pal_preview(work_);
                }
                if (b == 1 && (state & ShiftMask)) {
                    lo_ = cur_ < i ? cur_ : i;
                    hi_ = cur_ < i ? i : cur_;
                } else {
                    cur_ = lo_ = hi_ = i;
                    host_->swatch_entry(i, b, false);
                }
                load_hsv();
                damage();
                host_->ui_flush();
                return;
            }
        }
    }
    if (drag_ != D_NONE)
        drag_to(x, y);
}

void PalEditor::drag_to(int x, int y)
{
    switch (drag_) {
    case D_MOVE: {
        damage();
        Rect b = box();
        x_ = x - grab_x_;
        y_ = y - grab_y_;
        if (x_ > W_ - 16 * u_)
            x_ = W_ - 16 * u_;
        if (y_ > H_ - k_title_h * u_)
            y_ = H_ - k_title_h * u_;
        if (x_ < 16 * u_ - b.w)
            x_ = 16 * u_ - b.w;
        if (y_ < 0)
            y_ = 0;
        if (kind_ == K_PANEL) {
            panel_x_ = x_;
            panel_y_ = y_;
        }
        damage();
        host_->ui_flush();
        break;
    }
    case D_SLIDER:
        slider_to(drag_k_, x);
        break;
    case D_SPEED:
        speed_to(x);
        break;
    case D_FIELD: {
        Rect f = field();
        set_hsv(h_, (double)(x - f.x) / (f.w - 1), 1 - (double)(y - f.y) / (f.h - 1));
        break;
    }
    case D_HUE: {
        Rect r = hue();
        double t = clamp01((double)(y - r.y) / (r.h - 1));
        set_hsv(t >= 1 ? 0.9999 : t, s_, v_);
        break;
    }
    case D_ALPHA: {
        Rect r = alpha();
        unsigned char c[4];
        memcpy(c, cur(), 4);
        c[3] = (unsigned char)(255 - (int)(clamp01((double)(y - r.y) / (r.h - 1)) * 255 + 0.5));
        set_rgba(c, true);
        break;
    }
    default:
        break;
    }
}

void PalEditor::slider_to(int k, int x)
{
    Rect s = slider(k);
    double t = clamp01((double)(x - s.x - u_) / (s.w - 3 * u_));
    if (k == 3 || !hsv_) {
        unsigned char c[4];
        memcpy(c, cur(), 4);
        c[k] = (unsigned char)(t * 255 + 0.5);
        set_rgba(c, k == 3);
        return;
    }
    if (k == 0)
        set_hsv(t * 359.0 / 360.0, s_, v_);
    else if (k == 1)
        set_hsv(h_, t, v_);
    else
        set_hsv(h_, s_, t);
}

void PalEditor::speed_to(int x)
{
    int r = range();
    if (r < 0)
        return;
    Rect s = speed();
    ti::Range& rg = work_.ranges[r];
    rg.rate = rate_of((double)(x - s.x - u_) / (s.w - 3 * u_));
    if (rg.rate > 0 && !rg.active)
        rg.active = true;
    changed();
}

/* The entries selected become a range, in place of those they overlap
 * (whose speed and direction it takes). */
void PalEditor::set_range()
{
    if (lo_ == hi_)
        return;
    ti::Range nr;
    nr.low = lo_;
    nr.high = hi_;
    nr.rate = 4096;
    nr.active = true;
    Colors& c = work_;
    int n = 0;
    bool took = false;
    for (int k = 0; k < c.nranges; k++) {
        const ti::Range& r = c.ranges[k];
        if (r.high < lo_ || r.low > hi_) {
            c.ranges[n++] = r;
        } else if (!took) {
            nr.rate = r.rate;
            nr.active = r.active;
            nr.reverse = r.reverse;
            took = true;
        }
    }
    c.nranges = n;
    if (n >= ti::k_max_ranges)
        return;
    /* Kept in order of their first entry. */
    int at = n;
    while (at > 0 && c.ranges[at - 1].low > lo_) {
        c.ranges[at] = c.ranges[at - 1];
        at--;
    }
    c.ranges[at] = nr;
    c.nranges = n + 1;
    lo_ = hi_ = cur_;
    changed();
}

void PalEditor::do_button(int b)
{
    switch (b) {
    case B_SET_RANGE:
        set_range();
        break;
    case B_UNSET: {
        int r = range();
        if (r < 0)
            break;
        for (int k = r; k + 1 < work_.nranges; k++)
            work_.ranges[k] = work_.ranges[k + 1];
        work_.nranges--;
        changed();
        break;
    }
    case B_OFF:
    case B_BACK:
    case B_FWD: {
        int r = range();
        if (r < 0)
            break;
        ti::Range& rg = work_.ranges[r];
        rg.active = b != B_OFF;
        if (b != B_OFF)
            rg.reverse = b == B_BACK;
        if (rg.active && rg.rate <= 0)
            rg.rate = 4096;
        changed();
        break;
    }
    case B_CYCLE:
        host_->pal_cycle();
        damage();
        host_->ui_flush();
        break;
    case B_RGB:
    case B_HSV:
        hsv_ = b == B_HSV;
        damage();
        host_->ui_flush();
        break;
    case B_RAMP:
    case B_HSV_RAMP:
        ramp(b == B_HSV_RAMP);
        break;
    case B_COPY: {
        unsigned char c[4];
        memcpy(c, work_.pal.c[cur_], 4);
        for (int i = lo_; i <= hi_; i++)
            memcpy(work_.pal.c[i], c, 4);
        changed();
        break;
    }
    case B_SWAP:
        if (lo_ != hi_) {
            unsigned char t[4];
            memcpy(t, work_.pal.c[lo_], 4);
            memcpy(work_.pal.c[lo_], work_.pal.c[hi_], 4);
            memcpy(work_.pal.c[hi_], t, 4);
            load_hsv();
            changed();
        }
        break;
    case B_RESET:
        if (colour_)
            memcpy(col_, orig_col_, 4);
        else
            work_ = orig_;
        load_hsv();
        changed();
        break;
    case B_CANCEL:
        finish(false);
        break;
    case B_OK:
    case B_CLOSE:
        finish(true);
        break;
    default:
        break;
    }
}

/* The entries between the range's ends, from one end to the other. */
void PalEditor::ramp(bool hsv)
{
    int n = hi_ - lo_;
    if (n < 2)
        return;
    const unsigned char* a = work_.pal.c[lo_];
    const unsigned char* b = work_.pal.c[hi_];
    double ha = 0, sa, va, hb = 0, sb, vb;
    rgb_to_hsv(a, &ha, &sa, &va);
    rgb_to_hsv(b, &hb, &sb, &vb);
    /* A grey end takes the other's hue; the hue goes the short way. */
    if (sa == 0)
        ha = hb;
    if (sb == 0)
        hb = ha;
    if (hb - ha > 0.5)
        hb -= 1;
    else if (ha - hb > 0.5)
        hb += 1;
    unsigned char ca[4], cb[4];
    memcpy(ca, a, 4);
    memcpy(cb, b, 4);
    for (int i = 1; i < n; i++) {
        double t = (double)i / n;
        unsigned char* e = work_.pal.c[lo_ + i];
        if (hsv) {
            hsv_to_rgb(ha + (hb - ha) * t, sa + (sb - sa) * t, va + (vb - va) * t, e);
        } else {
            for (int k = 0; k < 3; k++)
                e[k] = (unsigned char)(ca[k] + (cb[k] - ca[k]) * t + 0.5);
        }
        e[3] = (unsigned char)(ca[3] + (cb[3] - ca[3]) * t + 0.5);
    }
    load_hsv();
    changed();
}

/* #RGB, #RRGGBB, #RRGGBBAA; or "R G B [A]" in decimal. */
void PalEditor::apply_text()
{
    unsigned char c[4];
    memcpy(c, cur(), 4);
    if (focus_ == 0) {
        const char* s = buf_;
        while (*s == ' ' || *s == '#')
            s++;
        int len = 0;
        unsigned v[8];
        for (; s[len] && len < 8; len++) {
            int ch = tolower((unsigned char)s[len]);
            if (!isxdigit(ch))
                break;
            v[len] = (unsigned)(isdigit(ch) ? ch - '0' : ch - 'a' + 10);
        }
        if (len == 3) {
            for (int k = 0; k < 3; k++)
                c[k] = (unsigned char)(v[k] * 17);
        } else if (len == 6 || len == 8) {
            for (int k = 0; k < len / 2; k++)
                c[k] = (unsigned char)(v[k * 2] * 16 + v[k * 2 + 1]);
        } else {
            return;
        }
    } else {
        int vals[4], nv = 0;
        const char* s = buf_;
        while (*s && nv < 4) {
            while (*s && !isdigit((unsigned char)*s))
                s++;
            if (!*s)
                break;
            int v = 0;
            while (isdigit((unsigned char)*s))
                v = v * 10 + (*s++ - '0');
            vals[nv++] = v > 255 ? 255 : v;
        }
        if (nv < 3)
            return;
        for (int k = 0; k < nv; k++)
            c[k] = (unsigned char)vals[k];
    }
    set_rgba(c, false);
}

bool PalEditor::key(XEvent* ev)
{
    char chars[8];
    KeySym ks = 0;
    int n = XLookupString(&ev->xkey, chars, sizeof(chars) - 1, &ks, 0);
    if (focus_ >= 0) {
        if (ks == XK_Return || ks == XK_KP_Enter) {
            apply_text();
            focus_ = -1;
        } else if (ks == XK_Escape) {
            focus_ = -1;
        } else if (ks == XK_Tab && kind_ == K_PANEL) {
            apply_text();
            focus_ = 1 - focus_;
            Rect t = text_box(focus_);
            press_at(t.x + u_, t.y + u_, 1, 0, 0);
        } else if (ks == XK_BackSpace) {
            size_t len = strlen(buf_);
            if (len)
                buf_[len - 1] = 0;
        } else if (n == 1 && (isxdigit((unsigned char)chars[0]) || chars[0] == ' ' ||
                              chars[0] == ',' || chars[0] == '#')) {
            size_t len = strlen(buf_);
            if (len < sizeof(buf_) - 1) {
                buf_[len] = chars[0];
                buf_[len + 1] = 0;
            }
        }
        damage();
        host_->ui_flush();
        return true;
    }
    if (ks == XK_Escape) {
        finish(false);
        return true;
    }
    if (ks == XK_Return || ks == XK_KP_Enter) {
        finish(true);
        return true;
    }
    return false;
}

/* ---- drawing ------------------------------------------------------------ */

void PalEditor::draw(tw::ClientImage* frame, const Rect& wr)
{
    if (!open() || !begin_part(frame, box(), wr, 16))
        return;
    if (kind_ == K_PANEL)
        draw_panel();
    else
        draw_picker();
    end_part();
}

void PalEditor::draw_button(int b)
{
    Rect r = button(b);
    if (!visible(r))
        return;
    int rg = kind_ == K_PANEL ? range() : -1;
    const ti::Range* ra = rg >= 0 ? &work_.ranges[rg] : 0;
    bool on = (b == B_RGB && !hsv_) || (b == B_HSV && hsv_) ||
              (b == B_CYCLE && host_->pal_cycling()) || (ra && b == B_OFF && !ra->active) ||
              (ra && b == B_BACK && ra->active && ra->reverse) ||
              (ra && b == B_FWD && ra->active && !ra->reverse);
    /* What needs a range (or a selection) and has none. */
    bool dim = ((b == B_UNSET || b == B_OFF || b == B_BACK || b == B_FWD) && !ra) ||
               ((b == B_SET_RANGE || b == B_RAMP || b == B_HSV_RAMP || b == B_COPY ||
                 b == B_SWAP) &&
                lo_ == hi_);
    fill(r, ov(on ? OV_UI_ACC : OV_UI_FACE));
    bevel(r, on);
    if (b == B_CLOSE) {
        mini(k_cross, r.x + (r.w - 7 * u_) / 2, r.y + (r.h - 7 * u_) / 2, ov(OV_UI_INK));
        return;
    }
    const char* s = button_label(b);
    text(r.x + (r.w - ui_text_w(s) * u_) / 2, r.y + u_, s,
         ov(on ? OV_UI_ACC_INK : dim ? OV_UI_DIM : OV_UI_INK));
}

void PalEditor::draw_cell(int i)
{
    Rect c = cell(i);
    if (!visible(Rect(c.x - u_, c.y - u_, c.w + 3 * u_, c.h + 3 * u_)))
        return;
    if (i >= entries(work_)) {
        outline(c, ov(OV_UI_DIM));
        return;
    }
    const unsigned char* e = work_.pal.c[i];
    if (mode_ == MODE_INDEXED && e[3] == 255)
        fill(c, vc_.index_pixel(i));
    else
        fill_rgba(c, e);
    /* Under the cells: the selection, else the ranges (the edited
     * entry's darker), each ending at its last entry. */
    int lo = lo_, hi = hi_, mark = OV_UI_ACC;
    if (lo_ == hi_) {
        int r = work_.range_of(i);
        if (r < 0)
            return;
        lo = work_.ranges[r].low;
        hi = work_.ranges[r].high;
        mark = r == range() ? OV_UI_INK : OV_UI_DIM;
    }
    if (i < lo || i > hi)
        return;
    bool last = i == hi || i % 16 == 15;
    fill(Rect(c.x, c.y + c.h, c.w + (last ? 0 : u_), u_), ov(mark));
}

void PalEditor::draw_speed()
{
    Rect s = speed();
    if (!visible(Rect(s.x - 32 * u_, s.y, s.w + 60 * u_, s.h)))
        return;
    int r = range();
    text(s.x - 32 * u_, s.y, "Speed", ov(r >= 0 ? OV_UI_INK : OV_UI_DIM));
    Rect in(s.x + u_, s.y + u_, s.w - 2 * u_, s.h - 2 * u_);
    fill(in, ov(OV_UI_LIGHT));
    bevel(s, true);
    if (r < 0)
        return;
    const ti::Range& rg = work_.ranges[r];
    int kx = in.x + (int)(rate_pos(rg.rate) * (in.w - u_) + 0.5);
    fill(Rect(kx - u_, s.y - u_, 3 * u_, s.h + 2 * u_), ov(OV_WHITE));
    fill(Rect(kx, s.y, u_, s.h), ov(OV_BLACK));
    /* Steps a second. */
    char num[16];
    double sps = rg.rate * 60.0 / 16384.0;
    sprintf(num, sps < 9.95 ? "%3.1f" : "%3.0f", sps);
    text(s.x + s.w + 3 * u_, s.y, num, ov(OV_UI_INK));
}

void PalEditor::draw_slider(int k)
{
    Rect s = slider(k);
    if (!visible(Rect(s.x - 8 * u_, s.y, s.w + 30 * u_, s.h)))
        return;
    text(s.x - 8 * u_, s.y, (hsv_ ? k_hsv_names : k_rgb_names)[k], ov(OV_UI_INK));
    Rect in(s.x + u_, s.y + u_, s.w - 2 * u_, s.h - 2 * u_);
    const unsigned char* c = cur();
    int cols = in.w / u_;
    /* The track shows the colours it sets. */
    for (int i = 0; i < cols; i++) {
        double t = cols > 1 ? (double)i / (cols - 1) : 0;
        unsigned char m[4];
        memcpy(m, c, 4);
        if (k == 3)
            m[3] = (unsigned char)(t * 255 + 0.5);
        else if (!hsv_)
            m[k] = (unsigned char)(t * 255 + 0.5);
        else if (k == 0)
            hsv_to_rgb(t * 359.0 / 360.0, 1, 1, m);
        else if (k == 1)
            hsv_to_rgb(h_, t, v_, m);
        else
            hsv_to_rgb(h_, s_, t, m);
        if (k != 3)
            m[3] = 255;
        fill_rgba(Rect(in.x + i * u_, in.y, u_, in.h), m);
    }
    bevel(s, true);
    double t;
    int value;
    if (k == 3 || !hsv_) {
        t = c[k] / 255.0;
        value = c[k];
    } else if (k == 0) {
        t = h_ * 360.0 / 359.0;
        value = (int)(h_ * 360 + 0.5) % 360;
    } else {
        t = k == 1 ? s_ : v_;
        value = (int)(t * 100 + 0.5);
    }
    int kx = in.x + (int)(clamp01(t) * (in.w - u_) + 0.5);
    fill(Rect(kx - u_, s.y - u_, 3 * u_, s.h + 2 * u_), ov(OV_WHITE));
    fill(Rect(kx, s.y, u_, s.h), ov(OV_BLACK));
    char num[8];
    sprintf(num, "%3d", value);
    text(s.x + s.w + 3 * u_, s.y, num, ov(OV_UI_INK));
}

void PalEditor::draw_field()
{
    Rect f = field();
    if (!visible(f))
        return;
    int cols = f.w / u_, rows = f.h / u_;
    for (int y = 0; y < rows; y++)
        for (int x = 0; x < cols; x++) {
            unsigned char m[4];
            hsv_to_rgb(h_, cols > 1 ? (double)x / (cols - 1) : 0,
                       rows > 1 ? 1 - (double)y / (rows - 1) : 1, m);
            m[3] = 255;
            fill_rgba(Rect(f.x + x * u_, f.y + y * u_, u_, u_), m);
        }
    int mx = f.x + (int)(s_ * (f.w - u_) + 0.5), my = f.y + (int)((1 - v_) * (f.h - u_) + 0.5);
    outline(Rect(mx - 2 * u_, my - 2 * u_, 5 * u_, 5 * u_), ov(OV_BLACK));
    outline(Rect(mx - u_, my - u_, 3 * u_, 3 * u_), ov(OV_WHITE));
    bevel(Rect(f.x - u_, f.y - u_, f.w + 2 * u_, f.h + 2 * u_), true);
}

void PalEditor::draw_strip(const Rect& r, bool is_hue)
{
    if (!visible(r))
        return;
    int rows = r.h / u_;
    const unsigned char* c = cur();
    for (int y = 0; y < rows; y++) {
        double t = rows > 1 ? (double)y / (rows - 1) : 0;
        unsigned char m[4];
        if (is_hue) {
            hsv_to_rgb(t >= 1 ? 0.9999 : t, 1, 1, m);
            m[3] = 255;
        } else {
            memcpy(m, c, 3);
            m[3] = (unsigned char)(255 - (int)(t * 255 + 0.5));
        }
        fill_rgba(Rect(r.x, r.y + y * u_, r.w, u_), m);
    }
    double t = is_hue ? h_ : 1 - c[3] / 255.0;
    int my = r.y + (int)(t * (r.h - u_) + 0.5);
    fill(Rect(r.x - u_, my - u_, r.w + 2 * u_, 3 * u_), ov(OV_WHITE));
    fill(Rect(r.x - u_, my, r.w + 2 * u_, u_), ov(OV_BLACK));
    bevel(Rect(r.x - u_, r.y - u_, r.w + 2 * u_, r.h + 2 * u_), true);
}

void PalEditor::draw_text_box(int f)
{
    Rect r = text_box(f);
    if (!visible(r))
        return;
    fill(r, ov(OV_UI_LIGHT));
    bevel(r, true);
    char s[40];
    const unsigned char* c = cur();
    if (focus_ == f)
        sprintf(s, "%s_", buf_);
    else if (f == 0 && c[3] == 255)
        sprintf(s, "#%02X%02X%02X", c[0], c[1], c[2]);
    else if (f == 0)
        sprintf(s, "#%02X%02X%02X%02X", c[0], c[1], c[2], c[3]);
    else
        sprintf(s, "%d %d %d %d", c[0], c[1], c[2], c[3]);
    /* What does not fit shows its end. */
    int fit = (r.w / u_ - 4) / k_ui_font_w;
    const char* p = s;
    if ((int)strlen(p) > fit)
        p += strlen(p) - fit;
    text(r.x + 2 * u_, r.y + u_, p, ov(OV_UI_INK));
    if (focus_ == f)
        outline(r, ov(OV_UI_ACC));
}

void PalEditor::draw_panel()
{
    Rect b = box();
    fill(b, ov(OV_UI_FACE));
    Rect t = title();
    fill(t, ov(OV_UI_ACC));
    char s[64];
    int rg = range();
    if (lo_ != hi_)
        sprintf(s, "Palette  %d, selected %d-%d", cur_, lo_, hi_);
    else if (rg >= 0)
        sprintf(s, "Palette  %d, range %d-%d", cur_, work_.ranges[rg].low,
                work_.ranges[rg].high);
    else
        sprintf(s, "Palette  %d of %d", cur_, entries(work_));
    text(t.x + 3 * u_, t.y + u_, s, ov(OV_UI_ACC_INK));
    for (int i = 0; i < 256; i++)
        draw_cell(i);
    /* The entry edited: white and black around it. */
    Rect c = cell(cur_);
    outline(Rect(c.x - u_, c.y - u_, c.w + 2 * u_, c.h + 2 * u_), ov(OV_WHITE));
    outline(c, ov(OV_BLACK));
    for (int k = 0; k < B_COUNT; k++)
        draw_button(k);
    Rect on = old_new();
    if (visible(on)) {
        Rect o(on.x, on.y, on.w / 2, on.h), n(on.x + on.w / 2, on.y, on.w - on.w / 2, on.h);
        fill_rgba(o, orig_.pal.c[cur_]);
        fill_rgba(n, work_.pal.c[cur_]);
        bevel(on, true);
    }
    for (int k = 0; k < 4; k++)
        draw_slider(k);
    draw_field();
    draw_strip(hue(), true);
    draw_text_box(0);
    draw_text_box(1);
    draw_speed();
    bevel(b, false);
}

void PalEditor::draw_picker()
{
    Rect b = box();
    fill(b, ov(OV_UI_FACE));
    Rect t = title();
    fill(t, ov(OV_UI_ACC));
    char s[32];
    if (colour_)
        sprintf(s, "%s", fg_ ? "FG" : "BG");
    else
        sprintf(s, "Entry %d", cur_);
    text(t.x + 3 * u_, t.y + u_, s, ov(OV_UI_ACC_INK));
    draw_button(B_CLOSE);
    draw_field();
    draw_strip(hue(), true);
    draw_strip(alpha(), false);
    draw_text_box(0);
    draw_button(B_OK);
    bevel(b, false);
}

} /* namespace ttrp */
