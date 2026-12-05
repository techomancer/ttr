/* The painted UI (ui.h). */
#include "ui.h"
#include "brush.h"
#include "picture.h"
#include "render.h"
#include "uifont.h"
#include "uiicons.h"
#include "xcolors.h"

#include <X11/IntrinsicP.h>
#include <X11/keysym.h>

#include <ctype.h>
#include <stdlib.h>
#include <string.h>

namespace ttrp {

const BuiltinBrush k_builtin_brushes[] = {
    { SHAPE_ROUND, 1 }, { SHAPE_ROUND, 2 }, { SHAPE_ROUND, 3 }, { SHAPE_ROUND, 5 },
    { SHAPE_ROUND, 7 }, { SHAPE_SQUARE, 2 }, { SHAPE_SQUARE, 4 }, { SHAPE_SQUARE, 6 },
    { SHAPE_DITHER, 4 }, { SHAPE_DITHER, 7 }
};
const int k_nbuiltin_brushes = (int)(sizeof(k_builtin_brushes) / sizeof(k_builtin_brushes[0]));

namespace {

/* The layout, in UI pixels (each u x u window pixels). */
const int k_bar_h = 12;
const int k_status_h = 12;
const int k_tb_w = 46;
const int k_btn_w = 21;
const int k_btn_h = 14;
const int k_brush_cols = 5;
const int k_brush_w = 8;
const int k_brush_h = 9;
const int k_fgbg_h = 18;
const int k_clear_w = 9;        /* the clear swatch beside FG/BG, with its gap */
const int k_item_h = 11;
const int k_sep_h = 5;
const int k_max_items = 64;
const int k_fade_step = 4;      /* of 16 a frame */
const int k_fade_ms = 16;

struct Scheme {
    const char* name;
    unsigned long face, light, dark, ink, dim, acc, acc_ink, desk;
    bool bevel;
};

const Scheme k_schemes[SCHEME_COUNT] = {
    { "stone", 0xa8a69e, 0xe8e6de, 0x585650, 0x101010, 0x6e6c66, 0x305890, 0xffffff, 0x4e4e4c,
      true },
    { "charcoal", 0x34363a, 0x50535a, 0x18191c, 0xd6d6ce, 0x7a7c80, 0xd68e2e, 0x101010,
      0x1e1f22, true },
    { "ink", 0x000000, 0xf0f0e8, 0xf0f0e8, 0xf0f0e8, 0x707070, 0xf0f0e8, 0x000000, 0x1c1c1e,
      false }
};

/* A check mark and a radio diamond, 7 x 7. */
const char* const k_check[7] = { "......#", ".....##", "#...##.", "##.##..", ".###...",
                                 "..#....", "......." };
const char* const k_radio[7] = { "...#...", "..###..", ".#####.", "#######", ".#####.",
                                 "..###..", "...#..." };
const char* const k_arrow[7] = { ".#.....", ".##....", ".###...", ".####..", ".###...",
                                 ".##....", ".#....." };

Rect isect(const Rect& a, const Rect& b)
{
    Rect r = a;
    r.clip(b);
    return r;
}

void fade_cb(XtPointer client, XtIntervalId*)
{
    ((Ui*)client)->tick();
}

int text_w(const char* s)
{
    return ui_text_w(s);
}

} /* namespace */

const char* ui_scheme_name(int s)
{
    return s >= 0 && s < SCHEME_COUNT ? k_schemes[s].name : "";
}

int ui_scheme_by_name(const char* name)
{
    if (!name)
        return -1;
    for (int s = 0; s < SCHEME_COUNT; s++) {
        const char* a = k_schemes[s].name;
        const char* b = name;
        while (*a && tolower((unsigned char)*b) == *a)
            a++, b++;
        if (!*a && !*b)
            return s;
    }
    return -1;
}

Ui::Ui(Widget timer_widget, ViewColors& vc, UiHost* host, const UiMenu* menus, int nmenus,
       const UiTool* tools, int ntools)
    : UiPaint(vc), tw_(timer_widget), host_(host), menus_(menus), nmenus_(nmenus), tools_(tools),
      ntools_(ntools), left_(true), scheme_(SCHEME_STONE), W_(1), H_(1), level_(16),
      target_(16), timer_(0), mode_(MODE_INDEXED), colors_(0), brush_(-1), menu_(-1), hot_(-1),
      sub_(-1), sub_hot_(-1), menu_pressed_(false), moved_(false), pressed_(false),
      last_click_(0), last_entry_(-1), pal_(vc, host), layers_(vc, host), sheet_(vc, host),
      preview_(vc, host, timer_widget), pane_pressed_(-1)
{
    for (int i = 0; i < PANE_COUNT; i++)
        pane_on_[i] = false;
    set_scheme(SCHEME_STONE);
}

Ui::~Ui()
{
    timer(false);
}

/* ---- settings ----------------------------------------------------------- */

void Ui::set_scale(int s)
{
    if (s < 1)
        s = 1;
    if (s > 8)
        s = 8;
    u_ = s;
    pal_.set_style(u_, bevels_);
    for (int i = 0; i < PANE_COUNT; i++)
        pane(i)->set_style(u_, bevels_);
    place_panes();
}

void Ui::set_left(bool left)
{
    if (left == left_)
        return;
    damage_all();
    left_ = left;
    place_panes();
    damage_all();
}

void Ui::set_scheme(int s)
{
    if (s < 0 || s >= SCHEME_COUNT)
        s = SCHEME_STONE;
    scheme_ = s;
    const Scheme& k = k_schemes[s];
    set_overlay_rgb(OV_UI_FACE, k.face);
    set_overlay_rgb(OV_UI_LIGHT, k.light);
    set_overlay_rgb(OV_UI_DARK, k.dark);
    set_overlay_rgb(OV_UI_INK, k.ink);
    set_overlay_rgb(OV_UI_DIM, k.dim);
    set_overlay_rgb(OV_UI_ACC, k.acc);
    set_overlay_rgb(OV_UI_ACC_INK, k.acc_ink);
    set_overlay_rgb(OV_OUTSIDE, k.desk);
    bevels_ = k.bevel;
    pal_.set_style(u_, bevels_);
    for (int i = 0; i < PANE_COUNT; i++)
        pane(i)->set_style(u_, bevels_);
}

void Ui::resize(int w, int h)
{
    W_ = w > 1 ? w : 1;
    H_ = h > 1 ? h : 1;
    pal_.resize(W_, H_);
    place_panes();
}

UiPane* Ui::pane(int i)
{
    if (i == PANE_SHEET)
        return &sheet_;
    if (i == PANE_PREVIEW)
        return &preview_;
    return &layers_;
}

void Ui::show_pane(int i, bool on)
{
    if (on == pane_on_[i])
        return;
    host_->ui_damage(dock_rect());
    pane_on_[i] = on;
    pane_pressed_ = -1;
    if (i == PANE_PREVIEW)
        preview_.show(on);
    place_panes();
    host_->ui_damage(dock_rect());
}

void Ui::place_panes()
{
    for (int i = 0; i < PANE_COUNT; i++) {
        pane(i)->place(pane_rect(i));
        if (pane_on_[i])
            pane(i)->changed();
    }
}

void Ui::set_picture(const Picture* p, SpriteView* s)
{
    layers_.set_picture(p);
    sheet_.set_page(p, s);
    preview_.set_page(p, s);
}

void Ui::sheet_changed()
{
    if (pane_on_[PANE_SHEET])
        sheet_.changed();
}

void Ui::open_palette(int i)
{
    if (colors_)
        pal_.open_panel(mode_, *colors_, i);
    host_->ui_flush();
}

/* ---- layout ------------------------------------------------------------- */

Rect Ui::bar() const
{
    return Rect(0, 0, W_, k_bar_h * u_);
}

Rect Ui::status() const
{
    return Rect(0, H_ - k_status_h * u_, W_, k_status_h * u_);
}

Rect Ui::toolbox() const
{
    int w = k_tb_w * u_;
    return Rect(left_ ? 0 : W_ - w, k_bar_h * u_, w, H_ - (k_bar_h + k_status_h) * u_);
}

Rect Ui::free_area() const
{
    int w = k_tb_w * u_;
    int pw = dock_rect().w;
    return Rect(left_ ? w : pw, k_bar_h * u_, W_ - w - pw, H_ - (k_bar_h + k_status_h) * u_);
}

Rect Ui::dock_rect() const
{
    bool any = false;
    for (int i = 0; i < PANE_COUNT; i++)
        any = any || pane_on_[i];
    if (!any)
        return Rect();
    int w = k_pane_w * u_;
    return Rect(left_ ? W_ - w : 0, k_bar_h * u_, w, H_ - (k_bar_h + k_status_h) * u_);
}

/* Preview keeps its height at the bottom; Layers and Sheet share the
 * rest, half each when both are shown. */
Rect Ui::pane_rect(int i) const
{
    Rect d = dock_rect();
    if (!pane_on_[i] || d.empty())
        return Rect();
    int ph = pane_on_[PANE_PREVIEW] ? PreviewPane::height() * u_ : 0;
    if (ph > d.h)
        ph = d.h;
    if (i == PANE_PREVIEW)
        return Rect(d.x, d.y + d.h - ph, d.w, ph);
    int rest = d.h - ph;
    if (pane_on_[PANE_LAYERS] && pane_on_[PANE_SHEET]) {
        int top = rest / 2;
        return i == PANE_LAYERS ? Rect(d.x, d.y, d.w, top) : Rect(d.x, d.y + top, d.w, rest - top);
    }
    return Rect(d.x, d.y, d.w, rest);
}

Rect Ui::tool_rect(int i) const
{
    Rect t = toolbox();
    return Rect(t.x + 2 * u_ + (i % 2) * k_btn_w * u_, t.y + 2 * u_ + (i / 2) * k_btn_h * u_,
                (k_btn_w - 1) * u_, (k_btn_h - 1) * u_);
}

Rect Ui::brush_rect(int i) const
{
    Rect t = toolbox();
    int rows = (ntools_ + 1) / 2;
    int y = t.y + 2 * u_ + rows * k_btn_h * u_ + 2 * u_;
    return Rect(t.x + 3 * u_ + (i % k_brush_cols) * k_brush_w * u_,
                y + (i / k_brush_cols) * k_brush_h * u_, k_brush_w * u_, k_brush_h * u_);
}

Rect Ui::fgbg_rect() const
{
    Rect last = brush_rect(((k_nbuiltin_brushes - 1) / k_brush_cols) * k_brush_cols);
    Rect t = toolbox();
    return Rect(t.x + 3 * u_, last.y + last.h + 3 * u_, (k_brush_cols * k_brush_w - k_clear_w) * u_,
                k_fgbg_h * u_);
}

Rect Ui::clear_rect() const
{
    Rect f = fgbg_rect();
    return Rect(f.x + f.w + 2 * u_, f.y, (k_clear_w - 2) * u_, f.h);
}

void Ui::palette_geom(int* x, int* y, int* cw, int* ch, int* cols, int* n) const
{
    Rect t = toolbox();
    Rect f = fgbg_rect();
    *x = t.x + 3 * u_;
    *y = f.y + f.h + 3 * u_;
    int avail = t.y + t.h - 2 * u_ - *y;
    *n = colors_ && colors_->pal.n > 0 ? colors_->pal.n : 256;
    int width = k_brush_cols * k_brush_w * u_;
    *cols = 4;
    for (;;) {
        *cw = width / *cols;
        int rows = (*n + *cols - 1) / *cols;
        *ch = rows ? avail / rows : *cw;
        if (*ch >= 3 * u_ || *cols >= 16)
            break;
        *cols *= 2;
    }
    if (*ch > 8 * u_)
        *ch = 8 * u_;
    if (*ch < 1)
        *ch = 1;
}

int Ui::title_x(int m) const
{
    int x = 4 * u_;
    for (int i = 0; i < m; i++)
        x += (text_w(menus_[i].title) + 10) * u_;
    return x;
}

Rect Ui::title_rect(int m) const
{
    return Rect(title_x(m) - 3 * u_, 0, (text_w(menus_[m].title) + 6) * u_, (k_bar_h - 1) * u_);
}

int Ui::items(int m, const MenuItem** out, int max) const
{
    int n = 0;
    int depth = 0;
    for (const MenuItem* it = menus_[m].items;; it++) {
        if (it->kind == MI_END) {
            if (depth == 0)
                break;
            depth--;
            continue;
        }
        if (depth == 0 && n < max)
            out[n++] = it;
        if (it->kind == MI_SUB)
            depth++;
    }
    return n;
}

int Ui::sub_items(const MenuItem* sub, const MenuItem** out, int max) const
{
    int n = 0;
    for (const MenuItem* it = sub + 1; it->kind != MI_END; it++)
        if (n < max)
            out[n++] = it;
    return n;
}

Rect Ui::menu_rect(const MenuItem* const* it, int n, int x, int y) const
{
    int lw = 0, aw = 0, h = 4;
    for (int i = 0; i < n; i++) {
        if (it[i]->kind == MI_SEP) {
            h += k_sep_h;
            continue;
        }
        h += k_item_h;
        const char* l = it[i]->label;
        const char* other = it[i]->cmd ? host_->ui_label(it[i]->cmd) : 0;
        int w = text_w(other ? other : l);
        if (w > lw)
            lw = w;
        int a = it[i]->kind == MI_SUB ? 6 : text_w(it[i]->accel);
        if (a > aw)
            aw = a;
    }
    int w = 10 + lw + (aw ? 18 + aw : 0) + 6;
    Rect r(x, y, w * u_, h * u_);
    if (r.x + r.w > W_)
        r.x = W_ - r.w;
    if (r.x < 0)
        r.x = 0;
    return r;
}

int Ui::item_at(const MenuItem* const* it, int n, const Rect& r, int wx, int wy) const
{
    if (!r.contains(wx, wy))
        return -1;
    int y = r.y + 2 * u_;
    for (int i = 0; i < n; i++) {
        int h = (it[i]->kind == MI_SEP ? k_sep_h : k_item_h) * u_;
        if (wy >= y && wy < y + h)
            return it[i]->kind == MI_SEP ? -1 : i;
        y += h;
    }
    return -1;
}

Rect Ui::sub_rect() const
{
    if (menu_ < 0 || sub_ < 0)
        return Rect();
    const MenuItem* it[k_max_items];
    int n = items(menu_, it, k_max_items);
    Rect m = menu_rect(it, n, title_x(menu_) - 3 * u_, (k_bar_h - 1) * u_);
    int y = m.y + 2 * u_;
    for (int i = 0; i < sub_ && i < n; i++)
        y += (it[i]->kind == MI_SEP ? k_sep_h : k_item_h) * u_;
    const MenuItem* si[k_max_items];
    int sn = sub_items(it[sub_], si, k_max_items);
    Rect r = menu_rect(si, sn, m.x + m.w - 3 * u_, y - 2 * u_);
    if (r.x < m.x + m.w - 3 * u_ && m.x - r.w + 3 * u_ >= 0)
        r.x = m.x - r.w + 3 * u_;
    return r;
}

/* ---- drawing primitives ------------------------------------------------- */

/* r in a colour: c's, or palette entry 'entry'. Dithered colours (RGB in
 * a CI window) and clear ones go pixel by pixel. */
void Ui::fill_colour(const Rect& r0, const Colour* c, int entry)
{
    Rect r = isect(r0, clip_);
    if (r.empty() || !colors_)
        return;
    bool indexed = mode_ == MODE_INDEXED;
    const unsigned char* rgb = c ? c->rgba : colors_->pal.c[entry & 255];
    bool clear = c && c->rgba[3] == 0;
    /* A clear FG or BG is the checkerboard; an entry with no alpha (it
     * paints clear) its colour above the diagonal and the checkerboard
     * below. */
    int e = c ? (indexed ? c->index : -1) : entry;
    bool no_alpha = e >= 0 && e < colors_->pal.n && colors_->pal.c[e][3] == 0;
    if ((c && c->clear) || no_alpha) {
        unsigned long ep = indexed ? vc_.index_pixel(e) : 0;
        for (int y = r.y; y < r.y + r.h; y++)
            for (int x = r.x; x < r.x + r.w; x++) {
                bool check = (c && c->clear) ||
                             (x - r0.x) * r0.h + (y - r0.y) * r0.w > r0.w * r0.h;
                px(x, y, check ? vc_.check_pixel(x, y)
                               : indexed ? ep : vc_.rgb_pixel(rgb[0], rgb[1], rgb[2], x, y));
            }
        return;
    }
    if (indexed) {
        fill(r, vc_.index_pixel(c ? c->index : entry));
        return;
    }
    if (!clear && !vc_.ci()) {
        fill(r, vc_.rgb_pixel(rgb[0], rgb[1], rgb[2], 0, 0));
        return;
    }
    for (int y = r.y; y < r.y + r.h; y++)
        for (int x = r.x; x < r.x + r.w; x++)
            px(x, y, clear ? vc_.check_pixel(x, y) : vc_.rgb_pixel(rgb[0], rgb[1], rgb[2], x, y));
}

/* ---- drawing the parts -------------------------------------------------- */

void Ui::draw_bar()
{
    Rect b = bar();
    fill(b, ov(OV_UI_FACE));
    fill(Rect(0, b.h - u_, W_, u_), ov(OV_UI_DARK));
    int end = 0;
    for (int m = 0; m < nmenus_; m++) {
        int x = title_x(m);
        unsigned long ink = ov(OV_UI_INK);
        if (m == menu_) {
            fill(title_rect(m), ov(OV_UI_ACC));
            ink = ov(OV_UI_ACC_INK);
        }
        const char* t = menus_[m].title;
        text(x, u_, t, ink);
        const char* k = strchr(t, menus_[m].mnemonic);
        if (k)
            fill(Rect(x + (int)(k - t) * k_ui_font_w * u_, 10 * u_, k_ui_font_w * u_, u_), ink);
        end = x + text_w(t) * u_;
    }
    int tw = text_w(title_.c_str()) * u_;
    int tx = W_ - tw - 4 * u_;
    if (tx > end + 16 * u_)
        text(tx, u_, title_.c_str(), ov(OV_UI_INK));
}

void Ui::draw_status()
{
    Rect s = status();
    fill(s, ov(OV_UI_FACE));
    fill(Rect(0, s.y, W_, u_), ov(k_schemes[scheme_].bevel ? OV_UI_LIGHT : OV_UI_INK));
    text(4 * u_, s.y + 2 * u_, status_.c_str(), ov(OV_UI_INK));
}

void Ui::draw_toolbox()
{
    Rect t = toolbox();
    fill(t, ov(OV_UI_FACE));
    fill(Rect(left_ ? t.x + t.w - u_ : t.x, t.y, u_, t.h), ov(OV_UI_DARK));
    int i;
    for (i = 0; i < ntools_; i++) {
        Rect r = tool_rect(i);
        if (isect(r, clip_).empty())
            continue;
        bool on = host_->ui_checked(tools_[i].cmd);
        if (on)
            fill(r, ov(OV_UI_ACC));
        bevel(r, on);
        icon(r.x + 3 * u_, r.y + u_, tools_[i].icon, ov(on ? OV_UI_ACC_INK : OV_UI_INK));
    }
    /* The built-in brushes, the one in use highlighted. */
    for (i = 0; i < k_nbuiltin_brushes; i++) {
        Rect cell = brush_rect(i);
        if (isect(cell, clip_).empty())
            continue;
        unsigned long ink = ov(OV_UI_INK);
        if (i == brush_) {
            fill(cell, ov(OV_UI_ACC));
            ink = ov(OV_UI_ACC_INK);
        }
        Brush b;
        if (!b.builtin(k_builtin_brushes[i].shape, k_builtin_brushes[i].size, MODE_INDEXED))
            continue;
        int ox = cell.x + (cell.w - b.width() * u_) / 2;
        int oy = cell.y + (cell.h - b.height() * u_) / 2;
        for (int y = 0; y < b.height(); y++)
            for (int x = 0; x < b.width(); x++)
                if (b.covers(x, y))
                    fill(Rect(ox + x * u_, oy + y * u_, u_, u_), ink);
    }
    /* BG, and FG over it. */
    Rect f = fgbg_rect();
    if (!isect(f, clip_).empty() && colors_) {
        fill_colour(f, &bg_, -1);
        outline(f, ov(OV_UI_INK));
        Rect fr(f.x + f.w / 4, f.y + 4 * u_, f.w / 2, f.h - 8 * u_);
        fill_colour(fr, &fg_, -1);
        outline(fr, ov(OV_UI_INK));
    }
    /* The clear swatch: FG or BG clear paints transparency. */
    Rect cr = clear_rect();
    if (!isect(cr, clip_).empty() && colors_) {
        Colour clr;
        clr.clear = true;
        fill_colour(cr, &clr, -1);
        bool on = fg_.clear || bg_.clear;
        outline(cr, ov(on ? OV_UI_ACC : OV_UI_INK));
        if (fg_.clear)
            fill(Rect(cr.x + 2 * u_, cr.y + 2 * u_, cr.w - 4 * u_, 2 * u_), ov(OV_WHITE));
        if (bg_.clear)
            fill(Rect(cr.x + 2 * u_, cr.y + cr.h - 4 * u_, cr.w - 4 * u_, 2 * u_), ov(OV_BLACK));
    }
    /* The palette, FG's and BG's entries marked. */
    if (!colors_)
        return;
    int px0, py0, cw, ch, cols, n;
    palette_geom(&px0, &py0, &cw, &ch, &cols, &n);
    Rect all(px0, py0, cw * cols, ch * ((n + cols - 1) / cols));
    if (isect(all, clip_).empty())
        return;
    int gap = ch >= 4 * u_ && cw >= 4 * u_ ? u_ : 0;
    for (i = 0; i < n; i++) {
        Rect cell(px0 + (i % cols) * cw, py0 + (i / cols) * ch, cw - gap, ch - gap);
        fill_colour(cell, 0, i);
    }
    if (ch >= 3 && cw >= 3) {
        if (bg_.index >= 0 && bg_.index < n && !bg_.clear) {
            int b = bg_.index;
            outline(Rect(px0 + (b % cols) * cw, py0 + (b / cols) * ch, cw - gap, ch - gap),
                    ov(OV_BLACK));
        }
        if (fg_.index >= 0 && fg_.index < n && !fg_.clear) {
            int k = fg_.index;
            Rect c(px0 + (k % cols) * cw - u_, py0 + (k / cols) * ch - u_, cw - gap + 2 * u_,
                   ch - gap + 2 * u_);
            outline(c, ov(OV_WHITE));
            outline(Rect(c.x + u_, c.y + u_, c.w - 2 * u_, c.h - 2 * u_), ov(OV_BLACK));
        }
    }
}

void Ui::draw_menu(const MenuItem* const* it, int n, const Rect& r, int hot)
{
    fill(r, ov(OV_UI_FACE));
    bevel(r, false);
    int y = r.y + 2 * u_;
    for (int i = 0; i < n; i++) {
        const MenuItem* m = it[i];
        if (m->kind == MI_SEP) {
            fill(Rect(r.x + 3 * u_, y + 2 * u_, r.w - 6 * u_, u_), ov(OV_UI_DARK));
            y += k_sep_h * u_;
            continue;
        }
        bool enabled = m->kind == MI_SUB || host_->ui_enabled(m->cmd);
        unsigned long ink = ov(enabled ? OV_UI_INK : OV_UI_DIM);
        if (i == hot && enabled) {
            fill(Rect(r.x + 2 * u_, y, r.w - 4 * u_, k_item_h * u_), ov(OV_UI_ACC));
            ink = ov(OV_UI_ACC_INK);
        }
        if ((m->kind == MI_TOGGLE || m->kind == MI_RADIO) && host_->ui_checked(m->cmd))
            mini(m->kind == MI_TOGGLE ? k_check : k_radio, r.x + 3 * u_, y + 2 * u_, ink);
        const char* label = m->label;
        const char* other = m->cmd ? host_->ui_label(m->cmd) : 0;
        if (other)
            label = other;
        int lx = r.x + 12 * u_;
        text(lx, y + u_, label, ink);
        const char* k = m->mnemonic ? strchr(label, m->mnemonic) : 0;
        if (k)
            fill(Rect(lx + (int)(k - label) * k_ui_font_w * u_, y + 10 * u_, k_ui_font_w * u_, u_),
                 ink);
        if (m->kind == MI_SUB)
            mini(k_arrow, r.x + r.w - 10 * u_, y + 2 * u_, ink);
        else if (m->accel)
            text(r.x + r.w - (6 + text_w(m->accel)) * u_, y + u_, m->accel, ink);
        y += k_item_h * u_;
    }
}

void Ui::draw_over(tw::ClientImage* frame, const Rect& wr)
{
    frame_ = frame;
    bool open = menu_ >= 0;
    struct Part {
        Rect r;
        int level;
        int which;
    } parts[5];
    int np = 0;
    parts[np].r = toolbox(), parts[np].level = level_, parts[np].which = 0, np++;
    parts[np].r = status(), parts[np].level = level_, parts[np].which = 1, np++;
    parts[np].r = bar(), parts[np].level = open ? 16 : level_, parts[np].which = 2, np++;
    if (open) {
        const MenuItem* it[k_max_items];
        int n = items(menu_, it, k_max_items);
        parts[np].r = menu_rect(it, n, title_x(menu_) - 3 * u_, (k_bar_h - 1) * u_);
        parts[np].level = 16, parts[np].which = 3, np++;
        if (sub_ >= 0)
            parts[np].r = sub_rect(), parts[np].level = 16, parts[np].which = 4, np++;
    }
    /* The pane first: the menus open over it. */
    for (int i = 0; i < PANE_COUNT; i++)
        if (pane_on_[i])
            pane(i)->draw(frame, wr, level_);
    for (int k = 0; k < np; k++) {
        if (!begin_part(frame, parts[k].r, wr, parts[k].level))
            continue;
        switch (parts[k].which) {
        case 0: draw_toolbox(); break;
        case 1: draw_status(); break;
        case 2: draw_bar(); break;
        case 3: {
            const MenuItem* it[k_max_items];
            int n = items(menu_, it, k_max_items);
            draw_menu(it, n, parts[k].r, sub_ >= 0 ? sub_ : hot_);
            drawn_menu_ = parts[k].r;
            break;
        }
        default: {
            const MenuItem* it[k_max_items];
            items(menu_, it, k_max_items);
            const MenuItem* si[k_max_items];
            int sn = sub_items(it[sub_], si, k_max_items);
            draw_menu(si, sn, parts[k].r, sub_hot_);
            drawn_sub_ = parts[k].r;
            break;
        }
        }
        end_part();
    }
    pal_.draw(frame, wr);
    frame_ = 0;
}

/* ---- state -------------------------------------------------------------- */

void Ui::damage_all()
{
    host_->ui_damage(bar());
    host_->ui_damage(status());
    host_->ui_damage(toolbox());
    host_->ui_damage(dock_rect());
    damage_menus();
}

void Ui::damage_menus()
{
    host_->ui_damage(drawn_menu_);
    host_->ui_damage(drawn_sub_);
    drawn_menu_ = drawn_sub_ = Rect();
    if (menu_ >= 0) {
        const MenuItem* it[k_max_items];
        int n = items(menu_, it, k_max_items);
        host_->ui_damage(menu_rect(it, n, title_x(menu_) - 3 * u_, (k_bar_h - 1) * u_));
        if (sub_ >= 0)
            host_->ui_damage(sub_rect());
    }
}

void Ui::show(bool on, bool animate)
{
    target_ = on ? 16 : 0;
    if (!on)
        close_menu();
    if (!animate) {
        level_ = target_;
        timer(false);
        damage_all();
        host_->ui_flush();
        return;
    }
    /* The first step at once: no lag. */
    tick();
}

void Ui::tick()
{
    timer_ = 0;
    if (level_ == target_)
        return;
    level_ += target_ > level_ ? k_fade_step : -k_fade_step;
    if ((target_ > level_ ? target_ - level_ : level_ - target_) < k_fade_step)
        level_ = target_;
    host_->ui_damage(bar());
    host_->ui_damage(status());
    host_->ui_damage(toolbox());
    host_->ui_damage(dock_rect());
    host_->ui_flush();
    if (level_ != target_)
        timer(true);
}

void Ui::timer(bool on)
{
    if (timer_) {
        XtRemoveTimeOut(timer_);
        timer_ = 0;
    }
    if (on)
        timer_ = XtAppAddTimeOut(XtWidgetToApplicationContext(tw_), k_fade_ms, fade_cb, this);
}

void Ui::set_title(const char* s)
{
    if (!strcmp(title_.c_str(), s ? s : ""))
        return;
    title_ = s ? s : "";
    host_->ui_damage(bar());
}

void Ui::set_status(const char* s)
{
    if (!strcmp(status_.c_str(), s ? s : ""))
        return;
    status_ = s ? s : "";
    if (level_ > 0)
        host_->ui_damage(status());
}

void Ui::set_swatches(Mode m, const Colors* c, const Colour& fg, const Colour& bg, int brush)
{
    mode_ = m;
    colors_ = c;
    fg_ = fg;
    bg_ = bg;
    brush_ = brush;
    if (level_ > 0)
        host_->ui_damage(toolbox());
}

void Ui::changed()
{
    if (level_ > 0)
        host_->ui_damage(toolbox());
    if (level_ > 0 && pane_on_[PANE_LAYERS])
        layers_.changed();
    if (menu_ >= 0)
        damage_menus();
}

bool Ui::covers(int wx, int wy) const
{
    if (pal_.covers(wx, wy))
        return true;
    if (menu_ >= 0) {
        if (bar().contains(wx, wy))
            return true;
        const MenuItem* it[k_max_items];
        int n = items(menu_, it, k_max_items);
        if (menu_rect(it, n, title_x(menu_) - 3 * u_, (k_bar_h - 1) * u_).contains(wx, wy))
            return true;
        if (sub_ >= 0 && sub_rect().contains(wx, wy))
            return true;
    }
    if (target_ < 16)
        return false;
    return bar().contains(wx, wy) || status().contains(wx, wy) || toolbox().contains(wx, wy) ||
           dock_rect().contains(wx, wy);
}

/* ---- menus -------------------------------------------------------------- */

void Ui::open_menu(int m)
{
    damage_menus();
    host_->ui_damage(bar());
    menu_ = m;
    hot_ = -1;
    sub_ = -1;
    sub_hot_ = -1;
    damage_menus();
    host_->ui_flush();
}

void Ui::close_menu()
{
    if (menu_ < 0)
        return;
    damage_menus();
    menu_ = -1;
    hot_ = sub_ = sub_hot_ = -1;
    menu_pressed_ = false;
    host_->ui_damage(bar());
    host_->ui_flush();
}

void Ui::activate(const MenuItem* it)
{
    if (!it || it->kind == MI_SEP)
        return;
    if (it->kind == MI_SUB) {
        const MenuItem* top[k_max_items];
        int n = items(menu_, top, k_max_items);
        for (int i = 0; i < n; i++)
            if (top[i] == it) {
                damage_menus();
                sub_ = i;
                hot_ = i;
                sub_hot_ = -1;
                damage_menus();
                host_->ui_flush();
            }
        return;
    }
    if (!host_->ui_enabled(it->cmd))
        return;
    int cmd = it->cmd;
    close_menu();
    host_->ui_command(cmd);
}

static int next_item(const MenuItem* const* it, int n, int from, int dir)
{
    for (int k = 1; k <= n; k++) {
        int i = ((from < 0 ? (dir > 0 ? -1 : 0) : from) + dir * k + n * 4) % n;
        if (it[i]->kind != MI_SEP)
            return i;
    }
    return -1;
}

bool Ui::menu_key(XEvent* ev)
{
    if (ev->type != KeyPress)
        return menu_ >= 0;
    KeySym ks = XLookupKeysym(&ev->xkey, 0);
    unsigned int st = ev->xkey.state;
    if (menu_ < 0) {
        if (ks == XK_F10 && (st & ShiftMask)) {
            open_menu(0);
            return true;
        }
        if ((st & Mod1Mask) && !(st & ControlMask) && ks >= XK_a && ks <= XK_z)
            for (int m = 0; m < nmenus_; m++)
                if (tolower((unsigned char)menus_[m].mnemonic) == (int)(ks - XK_a + 'a')) {
                    open_menu(m);
                    return true;
                }
        return false;
    }
    const MenuItem* it[k_max_items];
    int n = items(menu_, it, k_max_items);
    const MenuItem* si[k_max_items];
    int sn = sub_ >= 0 ? sub_items(it[sub_], si, k_max_items) : 0;
    bool in_sub = sub_ >= 0;
    switch (ks) {
    case XK_Escape:
        if (in_sub) {
            damage_menus();
            sub_ = -1;
            damage_menus();
            host_->ui_flush();
        } else {
            close_menu();
        }
        return true;
    case XK_Left:
        if (in_sub) {
            damage_menus();
            sub_ = -1;
            damage_menus();
            host_->ui_flush();
        } else {
            open_menu((menu_ + nmenus_ - 1) % nmenus_);
        }
        return true;
    case XK_Right:
        if (!in_sub && hot_ >= 0 && it[hot_]->kind == MI_SUB) {
            activate(it[hot_]);
            sub_hot_ = next_item(si, sub_items(it[sub_], si, k_max_items), -1, 1);
            damage_menus();
            host_->ui_flush();
        } else {
            open_menu((menu_ + 1) % nmenus_);
        }
        return true;
    case XK_Up:
    case XK_Down: {
        int dir = ks == XK_Down ? 1 : -1;
        damage_menus();
        if (in_sub)
            sub_hot_ = next_item(si, sn, sub_hot_, dir);
        else
            hot_ = next_item(it, n, hot_, dir);
        damage_menus();
        host_->ui_flush();
        return true;
    }
    case XK_Return:
    case XK_KP_Enter:
    case XK_space:
        if (in_sub && sub_hot_ >= 0)
            activate(si[sub_hot_]);
        else if (!in_sub && hot_ >= 0)
            activate(it[hot_]);
        return true;
    default:
        break;
    }
    bool letter = ks >= XK_a && ks <= XK_z, digit = ks >= XK_0 && ks <= XK_9;
    if (letter || digit) {
        int c = letter ? (int)(ks - XK_a + 'a') : (int)(ks - XK_0 + '0');
        const MenuItem* const* list = in_sub ? si : it;
        int ln = in_sub ? sn : n;
        for (int i = 0; i < ln; i++)
            if (list[i]->kind != MI_SEP && tolower((unsigned char)list[i]->mnemonic) == c) {
                activate(list[i]);
                return true;
            }
    }
    return true;
}

/* ---- input -------------------------------------------------------------- */

/* A middle click in the toolbox: the picker on a swatch, or on FG or BG
 * (their entries in an indexed picture, their colours in an RGB one). */
void Ui::middle_click(int x, int y)
{
    if (!colors_)
        return;
    Rect f = fgbg_rect();
    if (f.contains(x, y)) {
        Rect fr(f.x + f.w / 4, f.y + 4 * u_, f.w / 2, f.h - 8 * u_);
        bool fg = fr.contains(x, y);
        const Colour& c = fg ? fg_ : bg_;
        if (mode_ == MODE_INDEXED)
            pal_.open_picker(mode_, *colors_, c.index, fg, c.rgba, x, y);
        else
            pal_.open_picker(mode_, *colors_, -1, fg, c.rgba, x, y);
        host_->ui_flush();
        return;
    }
    int px0, py0, cw, ch, cols, n;
    palette_geom(&px0, &py0, &cw, &ch, &cols, &n);
    if (x < px0 || y < py0 || x >= px0 + cw * cols || cw <= 0 || ch <= 0)
        return;
    int i = ((y - py0) / ch) * cols + (x - px0) / cw;
    if (i < 0 || i >= n)
        return;
    pal_.open_picker(mode_, *colors_, i, true, colors_->pal.c[i], x, y);
    host_->ui_flush();
}

bool Ui::input(XEvent* ev)
{
    if (pane_pressed_ >= 0 && (ev->type == MotionNotify || ev->type == ButtonRelease)) {
        pane(pane_pressed_)->input(ev);
        if (ev->type == ButtonRelease) {
            pane_pressed_ = -1;
            pressed_ = false;
        }
        return true;
    }
    if (menu_ < 0 && !pressed_ && pal_.input(ev))
        return true;
    switch (ev->type) {
    case KeyPress:
    case KeyRelease:
        return menu_key(ev);
    case ButtonPress: {
        int x = ev->xbutton.x, y = ev->xbutton.y, b = ev->xbutton.button;
        if (menu_ >= 0) {
            if (b == 4 || b == 5)
                return true;
            if (bar().contains(x, y)) {
                for (int m = 0; m < nmenus_; m++)
                    if (title_rect(m).contains(x, y)) {
                        if (m == menu_) {
                            close_menu();
                        } else {
                            open_menu(m);
                            menu_pressed_ = true;
                            moved_ = false;
                        }
                        return true;
                    }
                close_menu();
                return true;
            }
            if (covers(x, y)) {
                menu_pressed_ = true;
                moved_ = true;
                return true;
            }
            close_menu();
            return true;
        }
        if (!covers(x, y))
            return false;
        pressed_ = true;
        for (int i = 0; i < PANE_COUNT; i++)
            if (pane_on_[i] && pane_rect(i).contains(x, y)) {
                pane_pressed_ = i;
                pane(i)->input(ev);
                return true;
            }
        if (b == 4 || b == 5)
            return true;
        if (bar().contains(x, y)) {
            for (int m = 0; m < nmenus_; m++)
                if (title_rect(m).contains(x, y)) {
                    open_menu(m);
                    menu_pressed_ = true;
                    moved_ = false;
                    pressed_ = false;
                }
            return true;
        }
        if (!toolbox().contains(x, y) || (b != 1 && b != 2 && b != 3))
            return true;
        if (b == 2) {
            middle_click(x, y);
            return true;
        }
        int i;
        for (i = 0; i < ntools_; i++)
            if (tool_rect(i).contains(x, y)) {
                host_->ui_command(tools_[i].cmd);
                return true;
            }
        for (i = 0; i < k_nbuiltin_brushes; i++)
            if (brush_rect(i).contains(x, y)) {
                host_->swatch_brush(k_builtin_brushes[i].shape, k_builtin_brushes[i].size);
                return true;
            }
        if (fgbg_rect().contains(x, y)) {
            host_->swatch_swap();
            return true;
        }
        if (clear_rect().contains(x, y)) {
            host_->swatch_clear(b);
            return true;
        }
        if (!colors_)
            return true;
        int px0, py0, cw, ch, cols, n;
        palette_geom(&px0, &py0, &cw, &ch, &cols, &n);
        if (x < px0 || y < py0 || x >= px0 + cw * cols || cw <= 0 || ch <= 0)
            return true;
        i = ((y - py0) / ch) * cols + (x - px0) / cw;
        if (i < 0 || i >= n)
            return true;
        bool dbl = i == last_entry_ && ev->xbutton.time - last_click_ < 400;
        last_click_ = ev->xbutton.time;
        last_entry_ = i;
        host_->swatch_entry(i, b, false);
        if (dbl)
            open_palette(i);
        return true;
    }
    case MotionNotify: {
        int x = ev->xmotion.x, y = ev->xmotion.y;
        if (menu_ >= 0) {
            moved_ = true;
            if (bar().contains(x, y)) {
                for (int m = 0; m < nmenus_; m++)
                    if (m != menu_ && title_rect(m).contains(x, y)) {
                        bool p = menu_pressed_;
                        open_menu(m);
                        menu_pressed_ = p;
                    }
                return true;
            }
            const MenuItem* it[k_max_items];
            int n = items(menu_, it, k_max_items);
            Rect mr = menu_rect(it, n, title_x(menu_) - 3 * u_, (k_bar_h - 1) * u_);
            int h = hot_, s = sub_, sh = sub_hot_;
            if (sub_ >= 0 && sub_rect().contains(x, y)) {
                const MenuItem* si[k_max_items];
                int sn = sub_items(it[sub_], si, k_max_items);
                sub_hot_ = item_at(si, sn, sub_rect(), x, y);
            } else if (mr.contains(x, y)) {
                hot_ = item_at(it, n, mr, x, y);
                if (hot_ >= 0 && it[hot_]->kind == MI_SUB) {
                    if (sub_ != hot_) {
                        sub_ = hot_;
                        sub_hot_ = -1;
                    }
                } else {
                    sub_ = -1;
                }
            }
            if (h != hot_ || s != sub_ || sh != sub_hot_) {
                int nh = hot_, ns = sub_, nsh = sub_hot_;
                hot_ = h, sub_ = s, sub_hot_ = sh;
                damage_menus();
                hot_ = nh, sub_ = ns, sub_hot_ = nsh;
                damage_menus();
                host_->ui_flush();
            }
            return true;
        }
        if (pressed_)
            return true;
        return covers(x, y);
    }
    case ButtonRelease: {
        int x = ev->xbutton.x, y = ev->xbutton.y;
        if (menu_ >= 0) {
            if (!menu_pressed_)
                return true;
            menu_pressed_ = false;
            if (!moved_)
                return true;
            const MenuItem* it[k_max_items];
            int n = items(menu_, it, k_max_items);
            if (sub_ >= 0 && sub_rect().contains(x, y)) {
                const MenuItem* si[k_max_items];
                int sn = sub_items(it[sub_], si, k_max_items);
                int i = item_at(si, sn, sub_rect(), x, y);
                if (i >= 0)
                    activate(si[i]);
                return true;
            }
            Rect mr = menu_rect(it, n, title_x(menu_) - 3 * u_, (k_bar_h - 1) * u_);
            int i = item_at(it, n, mr, x, y);
            if (i >= 0 && it[i]->kind != MI_SUB)
                activate(it[i]);
            else if (!mr.contains(x, y) && !bar().contains(x, y))
                close_menu();
            return true;
        }
        if (pressed_) {
            pressed_ = false;
            return true;
        }
        return false;
    }
    default:
        return false;
    }
}

} /* namespace ttrp */
