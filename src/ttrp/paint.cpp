/* Painting (paint.h). */
#include "paint.h"
#include "picture.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

namespace ttrp {

namespace {

const char* const k_modes[DM_COUNT] = { "matte", "color", "replace", "smear",
                                        "shade", "blend", "cycle", "smooth" };

int bayer8(int x, int y)
{
    static const unsigned char m[8][8] = {
        { 0, 32, 8, 40, 2, 34, 10, 42 },  { 48, 16, 56, 24, 50, 18, 58, 26 },
        { 12, 44, 4, 36, 14, 46, 6, 38 }, { 60, 28, 52, 20, 62, 30, 54, 22 },
        { 3, 35, 11, 43, 1, 33, 9, 41 },  { 51, 19, 59, 27, 49, 17, 57, 25 },
        { 15, 47, 7, 39, 13, 45, 5, 37 }, { 63, 31, 55, 23, 61, 29, 53, 21 },
    };
    return m[y & 7][x & 7];
}

/* An undo step for the length of a call, unless one is open. */
class Step {
public:
    Step(Picture& p, const char* name) : p_(p), own_(!p.undo.recording())
    {
        if (own_)
            p_.undo.begin(name);
    }
    ~Step()
    {
        if (own_)
            p_.undo.end();
    }

private:
    Picture& p_;
    bool own_;
};

} /* namespace */

const char* draw_mode_name(int m)
{
    return m >= 0 && m < DM_COUNT ? k_modes[m] : "matte";
}

int draw_mode_of(const char* name)
{
    for (int m = 0; m < DM_COUNT; m++)
        if (strcmp(name, k_modes[m]) == 0)
            return m;
    return -1;
}

int nearest_entry(const Colors& c, int r, int g, int b, int low, int high)
{
    if (low < 0)
        low = 0;
    if (high >= c.pal.n)
        high = c.pal.n - 1;
    int best = low;
    long bd = -1;
    for (int i = low; i <= high; i++) {
        const unsigned char* e = c.pal.c[i];
        long dr = e[0] - r, dg = e[1] - g, db = e[2] - b;
        /* Weighted for the eye, roughly: green counts most. */
        long d = dr * dr * 3 + dg * dg * 4 + db * db * 2;
        if (bd < 0 || d < bd) {
            bd = d;
            best = i;
        }
    }
    return best;
}

Painter::Painter(Picture& p, const PaintState& st, bool right)
    : pic_(p), layer_(p.cur()), st_(st), right_(right), bpp_(p.bpp()), open_(false),
      rng_(st.seed ? st.seed : 1), cycle_(0), have_last_(false), have_prev_(false),
      have_pend_(false), last_x_(0), last_y_(0), prev_x_(0), prev_y_(0), pend_x_(0), pend_y_(0),
      line_skip_(false)
{
    for (int i = 0; i < 64; i++)
        smear_ok_[i] = false;
}

Painter::~Painter()
{
    end();
}

void Painter::begin(const char* name)
{
    if (open_)
        return;
    pic_.undo.begin(name);
    open_ = true;
}

void Painter::end()
{
    if (!open_)
        return;
    finish();
    layer_->compact(dirty_);
    pic_.undo.end();
    open_ = false;
}

unsigned long Painter::rnd()
{
    rng_ = rng_ * 1103515245UL + 12345UL;
    return (rng_ >> 8) & 0xffffUL;
}

void Painter::colour_px(const Colour& c, unsigned char* px) const
{
    const ti::Palette& pal = pic_.colors.pal;
    if (c.clear || (bpp_ == 2 && c.index >= 0 && c.index < pal.n && pal.c[c.index][3] == 0)) {
        px[0] = px[1] = px[2] = px[3] = 0;
        return;
    }
    if (bpp_ == 2) {
        px[0] = (unsigned char)c.index;
        px[1] = 255;
    } else {
        memcpy(px, c.rgba, 4);
    }
}

void Painter::write(int x, int y, const unsigned char* px, int strength, bool replace, bool any)
{
    if (x < 0 || y < 0 || x >= pic_.width() || y >= pic_.height() || layer_->locked)
        return;
    if (!st_.clip.empty() && !st_.clip.contains(x, y))
        return;
    int s = strength;
    if (st_.selection && !any) {
        int m = st_.selection->at(x, y);
        if (!m)
            return;
        s = s * m / 255;
    }
    const unsigned char* cur = layer_->at(x, y);
    int a = bpp_ - 1;
    /* A clear colour erases, by the strength; under an alpha lock it
     * cannot. */
    bool erase = !px[a];
    if (layer_->lock_alpha && (!cur[a] || erase))
        return;
    unsigned char out[4];
    if (bpp_ == 2) {
        if (s < 128)
            return;
        out[0] = erase ? 0 : px[0];
        out[1] = erase ? 0 : 255;
    } else if (erase) {
        memcpy(out, cur, 4);
        out[3] = (unsigned char)((cur[3] * (255 - s) + 127) / 255);
        if (!out[3])
            out[0] = out[1] = out[2] = 0;
    } else if (replace) {
        for (int k = 0; k < 4; k++)
            out[k] = (unsigned char)((px[k] * s + cur[k] * (255 - s) + 127) / 255);
        if (!out[3])
            out[0] = out[1] = out[2] = 0;
    } else {
        int sa = (px[3] * s + 127) / 255;
        if (!sa)
            return;
        int ca = cur[3];
        int oa = sa * 255 + ca * (255 - sa);
        for (int k = 0; k < 3; k++)
            out[k] = (unsigned char)((px[k] * sa * 255 + cur[k] * ca * (255 - sa) + oa / 2) / oa);
        out[3] = (unsigned char)((oa + 127) / 255);
    }
    if (layer_->lock_alpha)
        out[a] = cur[a];
    if (memcmp(out, cur, (size_t)bpp_) == 0)
        return;
    unsigned char* d = layer_->put(x, y, &pic_.undo);
    if (!d)
        return;
    memcpy(d, out, (size_t)bpp_);
    dirty_.add(x, y);
    damage_.add(x, y);
}

int Painter::copies(int x, int y, Copy* out, int max) const
{
    int n = 0;
    const Symmetry& s = st_.sym;
    /* A copy on the axis is the same dab when flipping cannot change the
     * brush (a built-in round or square one), and must not be painted
     * twice (Shade, Cycle). */
    const Brush* b = st_.brush;
    bool same = b && b->shape_only() && b->size() > 0 && b->shape() != SHAPE_DITHER;
#define TTRP_ADD(ax, ay, afx, afy)                                                                \
    do {                                                                                          \
        int ix_ = (ax), iy_ = (ay);                                                               \
        bool fx_ = (afx), fy_ = (afy), dup_ = false;                                              \
        for (int k_ = 0; k_ < n && !dup_; k_++)                                                   \
            dup_ = out[k_].x == ix_ && out[k_].y == iy_ &&                                        \
                   (same || (out[k_].fx == fx_ && out[k_].fy == fy_));                            \
        if (!dup_ && n < max) {                                                                   \
            out[n].x = ix_;                                                                       \
            out[n].y = iy_;                                                                       \
            out[n].fx = fx_;                                                                      \
            out[n].fy = fy_;                                                                      \
            n++;                                                                                  \
        }                                                                                         \
    } while (0)
    TTRP_ADD(x, y, false, false);
    if (s.kind == SYM_MIRROR) {
        if (s.mirror_x)
            TTRP_ADD(s.cx2 - x, y, true, false);
        if (s.mirror_y)
            TTRP_ADD(x, s.cy2 - y, false, true);
        if (s.mirror_x && s.mirror_y)
            TTRP_ADD(s.cx2 - x, s.cy2 - y, true, true);
    } else if (s.kind == SYM_POINT && s.order > 1) {
        double cx = s.cx2 / 2.0, cy = s.cy2 / 2.0;
        for (int m = 0; m < (s.point_mirror ? 2 : 1); m++) {
            double dx = (m ? cx - x : x - cx), dy = y - cy;
            for (int k = 0; k < s.order; k++) {
                if (!m && !k)
                    continue;
                double a = 2 * 3.14159265358979323846 * k / s.order;
                double rx = dx * cos(a) - dy * sin(a), ry = dx * sin(a) + dy * cos(a);
                TTRP_ADD((int)floor(cx + rx + 0.5), (int)floor(cy + ry + 0.5), m != 0, false);
            }
        }
    } else if (s.kind == SYM_TILE && s.tile_w > 0 && s.tile_h > 0) {
        int bw = st_.brush ? st_.brush->width() : 1, bh = st_.brush ? st_.brush->height() : 1;
        int x0 = x % s.tile_w - s.tile_w, y0 = y % s.tile_h - s.tile_h;
        for (int ty = y0; ty < pic_.height() + bh; ty += s.tile_h)
            for (int tx = x0; tx < pic_.width() + bw; tx += s.tile_w)
                if (tx + bw > 0 && ty + bh > 0)
                    TTRP_ADD(tx, ty, false, false);
    }
    /* Wrapping in a cell: each copy again a cell's width or height away
     * each way, so what goes past an edge comes back at the other. */
    if (st_.wrap && !st_.clip.empty()) {
        int base = n;
        for (int k = 0; k < base; k++)
            for (int j = -1; j <= 1; j++)
                for (int i = -1; i <= 1; i++)
                    if (i || j)
                        TTRP_ADD(out[k].x + i * st_.clip.w, out[k].y + j * st_.clip.h, out[k].fx,
                                 out[k].fy);
    }
#undef TTRP_ADD
    return n;
}

void Painter::dab(int x, int y)
{
    if (!st_.brush || layer_->locked)
        return;
    Step step(pic_, "Paint");
    Copy c[1024];
    int n = copies(x, y, c, 1024);
    for (int i = 0; i < n; i++)
        dab_one(c[i].x, c[i].y, c[i].fx, c[i].fy, i);
    cycle_++;
}

void Painter::dab_one(int x, int y, bool fx, bool fy, int copy)
{
    const Brush& b = *st_.brush;
    const Colors& cols = pic_.colors;
    int bw = b.width(), bh = b.height();
    int hx = fx ? bw - 1 - b.handle_x() : b.handle_x();
    int hy = fy ? bh - 1 - b.handle_y() : b.handle_y();
    int ox = x - hx, oy = y - hy;
    int a = bpp_ - 1;
    int strength = bpp_ == 4 ? st_.opacity : 255;
    const Colour& paint = right_ ? st_.bg : st_.fg;
    unsigned char cpx[4];
    colour_px(paint, cpx);
    int mode = st_.mode;

    /* Cycle: the next colour of FG's range. */
    if (mode == DM_CYCLE) {
        int r = cols.range_of(st_.fg.index);
        if (r >= 0) {
            const ti::Range& rg = cols.ranges[r];
            int len = rg.high - rg.low + 1;
            int i = rg.low + ((st_.fg.index - rg.low + cycle_) % len + len) % len;
            if (bpp_ == 2) {
                cpx[0] = (unsigned char)i;
                cpx[1] = 255;
            } else {
                memcpy(cpx, cols.pal.c[i], 3);
                cpx[3] = 255;
            }
        }
    }

    /* The modes that read the picture work from a copy of the area as it
     * was before this dab (with a border for Smooth, and the last
     * position's area for Smear). */
    int sx = 0, sy = 0;
    bool smear = mode == DM_SMEAR && copy < 64;
    if (smear) {
        if (!smear_ok_[copy]) {
            smear_ok_[copy] = true;
            smear_x_[copy] = x;
            smear_y_[copy] = y;
            return;
        }
        sx = smear_x_[copy] - x;
        sy = smear_y_[copy] - y;
        smear_x_[copy] = x;
        smear_y_[copy] = y;
    }
    unsigned char* snap = 0;
    int snx = 0, sny = 0, snw = 0, snh = 0;
    if (mode == DM_SMOOTH || smear) {
        snx = ox - 1 + (smear ? (sx < 0 ? sx : 0) : 0);
        sny = oy - 1 + (smear ? (sy < 0 ? sy : 0) : 0);
        snw = bw + 2 + (smear ? (sx < 0 ? -sx : sx) : 0);
        snh = bh + 2 + (smear ? (sy < 0 ? -sy : sy) : 0);
        snap = (unsigned char*)malloc((size_t)snw * snh * bpp_);
        if (!snap)
            return;
        for (int yy = 0; yy < snh; yy++)
            for (int xx = 0; xx < snw; xx++)
                memcpy(snap + ((size_t)yy * snw + xx) * bpp_, layer_->at(snx + xx, sny + yy),
                       (size_t)bpp_);
    }
#define TTRP_SNAP(px_, py_) (snap + ((size_t)((py_) - sny) * snw + ((px_) - snx)) * bpp_)

    int range = cols.range_of(st_.fg.index);
    for (int by = 0; by < bh; by++)
        for (int bx = 0; bx < bw; bx++) {
            const unsigned char* bp = b.at(fx ? bw - 1 - bx : bx, fy ? bh - 1 - by : by);
            if (!bp[a] && !(mode == DM_REPLACE && !b.shape_only()))
                continue;
            int px = ox + bx, py = oy + by;
            unsigned char out[4];
            switch (mode) {
            case DM_MATTE:
            case DM_COLOR:
            case DM_CYCLE:
            case DM_REPLACE: {
                if (b.shape_only()) {
                    /* Replace sets the colour, alpha and all: a clear
                     * colour erases. */
                    write(px, py, cpx, strength, mode == DM_REPLACE);
                    break;
                }
                bool is_bg = !st_.bg.clear && (bpp_ == 2 ? bp[1] && bp[0] == st_.bg.index
                                                         : memcmp(bp, st_.bg.rgba, 4) == 0);
                if (mode == DM_REPLACE) {
                    /* The right button paints the brush's shape in BG. */
                    if (!right_)
                        write(px, py, bp, strength, true);
                    else if (bp[a])
                        write(px, py, cpx, strength, false);
                } else if (!is_bg) {
                    write(px, py, mode == DM_MATTE && !right_ ? bp : cpx, strength, false);
                }
                break;
            }
            case DM_SHADE: {
                if (range < 0)
                    break;
                const unsigned char* cur = layer_->at(px, py);
                if (!cur[a])
                    break;
                const ti::Range& rg = cols.ranges[range];
                int step = right_ ? -1 : 1;
                if (bpp_ == 2) {
                    if (cur[0] < rg.low || cur[0] > rg.high)
                        break;
                    int ni = cur[0] + step;
                    if (ni < rg.low || ni > rg.high)
                        break;
                    out[0] = (unsigned char)ni;
                    out[1] = 255;
                } else {
                    int e = nearest_entry(cols, cur[0], cur[1], cur[2], rg.low, rg.high);
                    int ne = e + step;
                    if (ne < rg.low || ne > rg.high)
                        break;
                    memcpy(out, cols.pal.c[ne], 3);
                    out[3] = cur[3];
                }
                write(px, py, out, strength, true);
                break;
            }
            case DM_BLEND: {
                const unsigned char* cur = layer_->at(px, py);
                if (!cur[a])
                    break;
                const unsigned char* src = b.shape_only() ? cpx : bp;
                unsigned char sc[4], dc[4];
                if (bpp_ == 2) {
                    memcpy(sc, cols.pal.c[src[0] < cols.pal.n ? src[0] : 0], 4);
                    memcpy(dc, cols.pal.c[cur[0] < cols.pal.n ? cur[0] : 0], 4);
                } else {
                    memcpy(sc, src, 4);
                    memcpy(dc, cur, 4);
                }
                int f = st_.blend;
                int mix[3];
                for (int k = 0; k < 3; k++)
                    mix[k] = (sc[k] * f + dc[k] * (255 - f) + 127) / 255;
                if (bpp_ == 2) {
                    int lo = range >= 0 ? cols.ranges[range].low : 0;
                    int hi = range >= 0 ? cols.ranges[range].high : cols.pal.n - 1;
                    out[0] = (unsigned char)nearest_entry(cols, mix[0], mix[1], mix[2], lo, hi);
                    out[1] = 255;
                } else {
                    out[0] = (unsigned char)mix[0];
                    out[1] = (unsigned char)mix[1];
                    out[2] = (unsigned char)mix[2];
                    out[3] = cur[3];
                }
                write(px, py, out, 255, true);
                break;
            }
            case DM_SMOOTH: {
                const unsigned char* cur = TTRP_SNAP(px, py);
                if (!cur[a])
                    break;
                int sum[3] = { 0, 0, 0 }, cnt = 0;
                for (int dy = -1; dy <= 1; dy++)
                    for (int dx = -1; dx <= 1; dx++) {
                        const unsigned char* q = TTRP_SNAP(px + dx, py + dy);
                        if (!q[a])
                            continue;
                        const unsigned char* c = bpp_ == 2
                                                     ? cols.pal.c[q[0] < cols.pal.n ? q[0] : 0]
                                                     : q;
                        sum[0] += c[0];
                        sum[1] += c[1];
                        sum[2] += c[2];
                        cnt++;
                    }
                if (bpp_ == 2) {
                    int lo = range >= 0 ? cols.ranges[range].low : 0;
                    int hi = range >= 0 ? cols.ranges[range].high : cols.pal.n - 1;
                    out[0] = (unsigned char)nearest_entry(cols, (sum[0] + cnt / 2) / cnt,
                                                          (sum[1] + cnt / 2) / cnt,
                                                          (sum[2] + cnt / 2) / cnt, lo, hi);
                    out[1] = 255;
                } else {
                    for (int k = 0; k < 3; k++)
                        out[k] = (unsigned char)((sum[k] + cnt / 2) / cnt);
                    out[3] = cur[3];
                }
                write(px, py, out, strength, true);
                break;
            }
            case DM_SMEAR: {
                const unsigned char* src = TTRP_SNAP(px + sx, py + sy);
                write(px, py, src, strength, true);
                break;
            }
            }
        }
#undef TTRP_SNAP
    free(snap);
}

namespace {

struct LineCtx {
    Painter* p;
    bool skip_first, skip_last;
    int count, total;
};

} /* namespace */

void Painter::line_cb(int x, int y, void* ctx)
{
    LineCtx* c = (LineCtx*)ctx;
    int i = c->count++;
    if ((i == 0 && c->skip_first) || (c->skip_last && i == c->total - 1))
        return;
    c->p->dab(x, y);
}

void Painter::line(int x0, int y0, int x1, int y1, bool skip_first)
{
    Step step(pic_, "Line");
    LineCtx c;
    c.p = this;
    c.skip_first = skip_first;
    c.skip_last = false;
    c.count = 0;
    c.total = 0;
    line_points(x0, y0, x1, y1, line_cb, &c);
}

void Painter::emit(int x, int y)
{
    if (!st_.pixel_perfect) {
        dab(x, y);
        return;
    }
    /* Pixel perfect: a point that makes an L with the ones before and
     * after it is left out. One point is held back to know. */
    if (have_pend_) {
        bool corner = have_prev_ && abs(x - prev_x_) == 1 && abs(y - prev_y_) == 1 &&
                      ((pend_x_ == prev_x_ && pend_y_ == y) || (pend_y_ == prev_y_ && pend_x_ == x));
        if (!corner) {
            dab(pend_x_, pend_y_);
            prev_x_ = pend_x_;
            prev_y_ = pend_y_;
            have_prev_ = true;
        }
    }
    pend_x_ = x;
    pend_y_ = y;
    have_pend_ = true;
}

void Painter::dab_cb(int x, int y, void* ctx)
{
    LineCtx* c = (LineCtx*)ctx;
    if (c->count++ == 0 && c->skip_first)
        return;
    c->p->emit(x, y);
}

void Painter::freehand(int x, int y)
{
    Step step(pic_, "Freehand");
    LineCtx c;
    c.p = this;
    c.skip_first = have_last_;
    c.skip_last = false;
    c.count = 0;
    c.total = 0;
    line_points(have_last_ ? last_x_ : x, have_last_ ? last_y_ : y, x, y, dab_cb, &c);
    last_x_ = x;
    last_y_ = y;
    have_last_ = true;
}

void Painter::finish()
{
    if (have_pend_) {
        Step step(pic_, "Freehand");
        dab(pend_x_, pend_y_);
        have_pend_ = false;
    }
    have_prev_ = false;
    have_last_ = false;
}

void Painter::rect(const Rect& r)
{
    if (r.empty())
        return;
    Step step(pic_, "Rectangle");
    int x0 = r.x, y0 = r.y, x1 = r.x + r.w - 1, y1 = r.y + r.h - 1;
    if (r.w == 1 || r.h == 1) {
        line(x0, y0, x1, y1, false);
        return;
    }
    line(x0, y0, x1, y0, false);
    line(x0, y1, x1, y1, false);
    for (int y = y0 + 1; y < y1; y++) {
        dab(x0, y);
        dab(x1, y);
    }
}

void Painter::ellipse(int cx, int cy, int rx, int ry)
{
    Step step(pic_, "Ellipse");
    LineCtx c;
    c.p = this;
    c.skip_first = false;
    c.skip_last = false;
    c.count = 0;
    c.total = 0;
    ellipse_points(cx, cy, rx, ry, line_cb, &c);
}

void Painter::polygon(const int* xy, int n, bool closed)
{
    if (n <= 0)
        return;
    Step step(pic_, "Polygon");
    if (n == 1) {
        dab(xy[0], xy[1]);
        return;
    }
    for (int i = 0; i + 1 < n; i++)
        line(xy[i * 2], xy[i * 2 + 1], xy[i * 2 + 2], xy[i * 2 + 3], i > 0);
    if (closed && n > 2) {
        LineCtx c;
        c.p = this;
        c.skip_first = true;
        c.skip_last = true;
        c.count = 0;
        /* The closing line's length in points, to leave out its last. */
        int dx = abs(xy[0] - xy[n * 2 - 2]), dy = abs(xy[1] - xy[n * 2 - 1]);
        c.total = (dx > dy ? dx : dy) + 1;
        line_points(xy[n * 2 - 2], xy[n * 2 - 1], xy[0], xy[1], line_cb, &c);
    }
}

void Painter::curve(int x0, int y0, int x1, int y1, int cx, int cy)
{
    Step step(pic_, "Curve");
    int len = abs(cx - x0) + abs(cy - y0) + abs(x1 - cx) + abs(y1 - cy);
    int n = len < 4 ? 4 : len;
    int px = x0, py = y0;
    dab(x0, y0);
    for (int i = 1; i <= n; i++) {
        double t = (double)i / n, u = 1 - t;
        int x = (int)floor(u * u * x0 + 2 * u * t * cx + t * t * x1 + 0.5);
        int y = (int)floor(u * u * y0 + 2 * u * t * cy + t * t * y1 + 0.5);
        if (x == px && y == py)
            continue;
        line(px, py, x, y, true);
        px = x;
        py = y;
    }
}

void Painter::airbrush(int x, int y)
{
    Step step(pic_, "Airbrush");
    int r = st_.airbrush_radius < 0 ? 0 : st_.airbrush_radius;
    for (int k = 0; k < st_.airbrush_dabs; k++) {
        int dx, dy;
        do {
            dx = (int)(rnd() % (unsigned long)(2 * r + 1)) - r;
            dy = (int)(rnd() % (unsigned long)(2 * r + 1)) - r;
        } while (dx * dx + dy * dy > r * r);
        dab(x + dx, y + dy);
    }
}

void Painter::gradient_px(int x, int y, double t, unsigned char* px)
{
    const Colors& cols = pic_.colors;
    if (t < 0)
        t = 0;
    if (t > 1)
        t = 1;
    if (right_)
        t = 1 - t;
    /* The colours: FG's range, else FG to BG. */
    int r = cols.range_of(st_.fg.index);
    int n = r >= 0 ? cols.ranges[r].high - cols.ranges[r].low + 1 : 2;
    double p = t * (n - 1);
    int i = (int)floor(p);
    double f = p - i;
    if (i >= n - 1) {
        i = n - 1;
        f = 0;
    }
    int j = i + 1 < n ? i + 1 : i;
    int pick = i;
    bool smooth = false;
    switch (st_.fill.dither) {
    case DITHER_ORDERED: pick = f > (bayer8(x, y) + 0.5) / 64.0 ? j : i; break;
    case DITHER_RANDOM: pick = f > (rnd() + 0.5) / 65536.0 ? j : i; break;
    default:
        if (bpp_ == 4)
            smooth = true;
        else
            pick = f >= 0.5 ? j : i;
        break;
    }
    unsigned char ci[4], cj[4];
    int ei = -1, ej = -1;
    if (r >= 0) {
        ei = cols.ranges[r].low + (smooth ? i : pick);
        ej = cols.ranges[r].low + j;
        memcpy(ci, cols.pal.c[ei], 4);
        memcpy(cj, cols.pal.c[ej], 4);
    } else {
        const Colour& a = (smooth ? i : pick) == 0 ? st_.fg : st_.bg;
        ei = a.index;
        memcpy(ci, bpp_ == 2 ? cols.pal.c[a.index] : a.rgba, 4);
        memcpy(cj, bpp_ == 2 ? cols.pal.c[st_.bg.index] : st_.bg.rgba, 4);
    }
    if (bpp_ == 2) {
        px[0] = (unsigned char)ei;
        px[1] = 255;
        return;
    }
    if (smooth) {
        for (int k = 0; k < 3; k++)
            px[k] = (unsigned char)(ci[k] + (cj[k] - ci[k]) * f + 0.5);
    } else {
        memcpy(px, ci, 3);
    }
    px[3] = 255;
}

void Painter::fill_span(int x, int y, int n, const unsigned char* px)
{
    unsigned char out[4];
    memcpy(out, px, (size_t)bpp_);
    if (bpp_ == 2) {
        if (!out[1])
            out[0] = 0;
        else
            out[1] = 255;
    } else if (!out[3]) {
        out[0] = out[1] = out[2] = 0;
    }
    const size_t bpp = (size_t)bpp_;
    while (n > 0) {
        int k;
        const unsigned char* cur = layer_->span(x, y, n, &k);
        /* Only from the first pixel that changes to the last: a tile
         * left as it is is not copied or kept for undo. */
        int a = 0, b = k - 1;
        if (cur) {
            while (a < k && memcmp(cur + a * bpp, out, bpp) == 0)
                a++;
            while (b >= a && memcmp(cur + b * bpp, out, bpp) == 0)
                b--;
        }
        if (a <= b) {
            unsigned char* d = layer_->put(x + a, y, &pic_.undo);
            if (!d)
                return;
            for (int i = 0; i <= b - a; i++)
                memcpy(d + i * bpp, out, bpp);
            Rect r(x + a, y, b - a + 1, 1);
            dirty_.unite(r);
            damage_.unite(r);
        }
        x += k;
        n -= k;
    }
}

void Painter::fill_mask(const Mask& m)
{
    if (layer_->locked)
        return;
    Step step(pic_, "Fill");
    Rect b = m.bounds();
    b.clip(pic_.bounds());
    if (st_.wrap && !st_.clip.empty() && !b.empty()) {
        /* What lies past the cell's edges comes back in it. */
        const Rect& c = st_.clip;
        Rect in = b;
        in.clip(c);
        if (in.x != b.x || in.y != b.y || in.w != b.w || in.h != b.h) {
            Mask w;
            if (!w.create(pic_.width(), pic_.height()))
                return;
            for (int y = b.y; y < b.y + b.h; y++)
                for (int x = b.x; x < b.x + b.w; x++) {
                    int v = m.at(x, y);
                    if (!v)
                        continue;
                    int wx = c.x + ((x - c.x) % c.w + c.w) % c.w;
                    int wy = c.y + ((y - c.y) % c.h + c.h) % c.h;
                    if (v > w.at(wx, wy))
                        w.set(wx, wy, (unsigned char)v);
                }
            PaintState ps = st_;
            ps.wrap = false;
            Painter p(pic_, ps, right_);
            p.fill_mask(w);
            dirty_.unite(p.dirty());
            damage_.unite(p.take_damage());
            return;
        }
    }
    if (!st_.clip.empty())
        b.clip(st_.clip);
    if (b.empty())
        return;
    const FillSettings& fs = st_.fill;
    int strength = bpp_ == 4 ? st_.opacity : 255;
    unsigned char cpx[4];
    colour_px(right_ ? st_.bg : st_.fg, cpx);

    /* Contour: each pixel's distance from the area's edge (chamfer 3-4
     * in two passes), over the largest. */
    unsigned short* dist = 0;
    int maxd = 1;
    if (fs.kind == FILL_GRADIENT && fs.grad == GRAD_CONTOUR) {
        dist = (unsigned short*)malloc(sizeof(unsigned short) * (size_t)b.w * b.h);
        if (!dist)
            return;
        for (int y = 0; y < b.h; y++)
            for (int x = 0; x < b.w; x++)
                dist[y * b.w + x] = m.at(b.x + x, b.y + y) ? 60000 : 0;
#define TTRP_D(xx, yy) ((xx) < 0 || (yy) < 0 || (xx) >= b.w || (yy) >= b.h ? 0 : dist[(yy) * b.w + (xx)])
        for (int y = 0; y < b.h; y++)
            for (int x = 0; x < b.w; x++) {
                unsigned short& d = dist[y * b.w + x];
                if (!d)
                    continue;
                int v = d;
                int c;
                if ((c = TTRP_D(x - 1, y) + 3) < v) v = c;
                if ((c = TTRP_D(x, y - 1) + 3) < v) v = c;
                if ((c = TTRP_D(x - 1, y - 1) + 4) < v) v = c;
                if ((c = TTRP_D(x + 1, y - 1) + 4) < v) v = c;
                d = (unsigned short)v;
            }
        for (int y = b.h - 1; y >= 0; y--)
            for (int x = b.w - 1; x >= 0; x--) {
                unsigned short& d = dist[y * b.w + x];
                if (!d)
                    continue;
                int v = d;
                int c;
                if ((c = TTRP_D(x + 1, y) + 3) < v) v = c;
                if ((c = TTRP_D(x, y + 1) + 3) < v) v = c;
                if ((c = TTRP_D(x + 1, y + 1) + 4) < v) v = c;
                if ((c = TTRP_D(x - 1, y + 1) + 4) < v) v = c;
                d = (unsigned short)v;
                if (v > maxd)
                    maxd = v;
            }
#undef TTRP_D
    }
    double lx = fs.x1 - fs.x0, ly = fs.y1 - fs.y0;
    double ll = lx * lx + ly * ly;
    /* One colour, opaque or clear, everywhere the mask is whole: by
     * spans. */
    const bool solid = fs.kind == FILL_SOLID || (fs.kind == FILL_PATTERN && !st_.brush);
    const bool spans = solid && !st_.selection && !layer_->lock_alpha &&
                       (bpp_ == 2 || (strength == 255 && (cpx[3] == 255 || cpx[3] == 0)));
    for (int y = b.y; y < b.y + b.h; y++)
        for (int x = b.x; x < b.x + b.w; x++) {
            int mv = m.at(x, y);
            if (!mv)
                continue;
            if (spans && mv == 255) {
                const unsigned char* row = m.row(y);
                int e = x + 1;
                while (e < b.x + b.w && row[e] == 255)
                    e++;
                fill_span(x, y, e - x, cpx);
                x = e - 1;
                continue;
            }
            int s = strength * mv / 255;
            unsigned char px[4];
            if (fs.kind == FILL_PATTERN && st_.brush) {
                const Brush& br = *st_.brush;
                int bx = ((x % br.width()) + br.width()) % br.width();
                int by = ((y % br.height()) + br.height()) % br.height();
                const unsigned char* bp = br.at(bx, by);
                if (!bp[bpp_ - 1])
                    continue;
                write(x, y, br.shape_only() ? cpx : bp, s, false);
                continue;
            }
            if (fs.kind != FILL_GRADIENT) {
                write(x, y, cpx, s, false);
                continue;
            }
            double t;
            switch (fs.grad) {
            case GRAD_HORIZONTAL: t = b.w > 1 ? (double)(x - b.x) / (b.w - 1) : 0; break;
            case GRAD_LINE:
                t = ll > 0 ? ((x - fs.x0) * lx + (y - fs.y0) * ly) / ll : 0;
                break;
            case GRAD_RADIAL:
                t = ll > 0 ? sqrt(((x - fs.x0) * (double)(x - fs.x0) +
                                   (y - fs.y0) * (double)(y - fs.y0)) / ll)
                           : 0;
                break;
            case GRAD_CONTOUR:
                t = maxd > 3 ? (double)(dist[(y - b.y) * b.w + (x - b.x)] - 3) / (maxd - 3) : 0;
                break;
            default: t = b.h > 1 ? (double)(y - b.y) / (b.h - 1) : 0; break;
            }
            gradient_px(x, y, t, px);
            write(x, y, px, s, false);
        }
    free(dist);
}

void Painter::fill_rect(const Rect& r)
{
    Mask m;
    if (!m.create(pic_.width(), pic_.height()))
        return;
    mask_rect(&m, r);
    fill_mask(m);
}

void Painter::fill_ellipse(int cx, int cy, int rx, int ry)
{
    Mask m;
    if (!m.create(pic_.width(), pic_.height()))
        return;
    mask_ellipse(&m, cx, cy, rx, ry);
    fill_mask(m);
}

void Painter::fill_polygon(const int* xy, int n)
{
    Mask m;
    if (!m.create(pic_.width(), pic_.height()))
        return;
    mask_polygon(&m, xy, n);
    fill_mask(m);
}

void Painter::flood(int x, int y)
{
    Mask m;
    if (!m.create(pic_.width(), pic_.height()))
        return;
    const Rect& c = st_.clip;
    if (!c.empty()) {
        /* In the sprite view: in the cell, where a point past its edge is
         * the cell's pixel there when it wraps. */
        if (st_.wrap) {
            x = c.x + ((x - c.x) % c.w + c.w) % c.w;
            y = c.y + ((y - c.y) % c.h + c.h) % c.h;
        } else if (!c.contains(x, y)) {
            return;
        }
    }
    mask_similar(&m, pic_, st_.fill.from_shown ? 0 : layer_, x, y, st_.fill.tolerance, true,
                 c.empty() ? 0 : &c);
    fill_mask(m);
}

void Painter::clear_to(const Colour& c)
{
    if (layer_->locked)
        return;
    Step step(pic_, "Clear");
    unsigned char px[4];
    colour_px(c, px);
    for (int y = 0; y < pic_.height(); y++)
        for (int x = 0; x < pic_.width(); x++)
            write(x, y, px, 255, true);
}

void Painter::erase_mask(const Mask& m, const Colour* c)
{
    if (layer_->locked)
        return;
    Step step(pic_, "Move");
    unsigned char px[4] = { 0, 0, 0, 0 };
    if (c)
        colour_px(*c, px);
    Rect b = m.bounds();
    b.clip(pic_.bounds());
    for (int y = b.y; y < b.y + b.h; y++)
        for (int x = b.x; x < b.x + b.w; x++) {
            int v = m.at(x, y);
            if (v)
                write(x, y, px, v, true, true);
        }
}

void Painter::stamp(const Brush& b, int ox, int oy)
{
    if (layer_->locked || b.mode() != pic_.mode())
        return;
    Step step(pic_, "Move");
    int a = bpp_ - 1;
    for (int y = 0; y < b.height(); y++)
        for (int x = 0; x < b.width(); x++) {
            const unsigned char* bp = b.at(x, y);
            if (bp[a])
                write(ox + x, oy + y, bp, 255, false, true);
        }
}

} /* namespace ttrp */
