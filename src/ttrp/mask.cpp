/* Masks and the shapes they share (mask.h). */
#include "mask.h"
#include "picture.h"

#include <stdlib.h>
#include <string.h>

namespace ttrp {

Mask::Mask() : w_(0), h_(0), m_(0) {}

Mask::~Mask()
{
    free(m_);
}

bool Mask::create(int w, int h)
{
    free(m_);
    m_ = 0;
    w_ = h_ = 0;
    bounds_ = Rect();
    if (w <= 0 || h <= 0)
        return false;
    m_ = (unsigned char*)calloc((size_t)w * h, 1);
    if (!m_)
        return false;
    w_ = w;
    h_ = h;
    return true;
}

bool Mask::copy(const Mask& o)
{
    if (w_ != o.w_ || h_ != o.h_ || !m_) {
        if (!create(o.w_, o.h_))
            return false;
    }
    memcpy(m_, o.m_, (size_t)w_ * h_);
    bounds_ = o.bounds_;
    return true;
}

bool Mask::empty() const
{
    for (int y = bounds_.y; y < bounds_.y + bounds_.h; y++) {
        const unsigned char* r = row(y);
        for (int x = bounds_.x; x < bounds_.x + bounds_.w; x++)
            if (r[x])
                return false;
    }
    return true;
}

void Mask::tighten()
{
    Rect b;
    for (int y = bounds_.y; y < bounds_.y + bounds_.h; y++) {
        const unsigned char* r = row(y);
        for (int x = bounds_.x; x < bounds_.x + bounds_.w; x++)
            if (r[x])
                b.add(x, y);
    }
    bounds_ = b;
}

void Mask::clear()
{
    if (m_)
        memset(m_, 0, (size_t)w_ * h_);
    bounds_ = Rect();
}

void Mask::fill()
{
    if (m_)
        memset(m_, 255, (size_t)w_ * h_);
    bounds_ = Rect(0, 0, w_, h_);
}

void Mask::combine(const Mask& o, SelOp op)
{
    if (o.w_ != w_ || o.h_ != h_)
        return;
    size_t n = (size_t)w_ * h_;
    switch (op) {
    case SEL_REPLACE:
        memcpy(m_, o.m_, n);
        bounds_ = o.bounds_;
        return;
    case SEL_ADD:
        for (size_t i = 0; i < n; i++)
            if (o.m_[i] > m_[i])
                m_[i] = o.m_[i];
        bounds_.unite(o.bounds_);
        return;
    case SEL_SUBTRACT:
        for (size_t i = 0; i < n; i++)
            m_[i] = (unsigned char)(m_[i] * (255 - o.m_[i]) / 255);
        tighten();
        return;
    case SEL_INTERSECT:
        for (size_t i = 0; i < n; i++)
            m_[i] = (unsigned char)(m_[i] * o.m_[i] / 255);
        bounds_.clip(o.bounds_);
        tighten();
        return;
    }
}

void Mask::invert()
{
    size_t n = (size_t)w_ * h_;
    for (size_t i = 0; i < n; i++)
        m_[i] = (unsigned char)(255 - m_[i]);
    bounds_ = Rect(0, 0, w_, h_);
    tighten();
}

void Mask::translate(int dx, int dy)
{
    if (!m_ || (dx == 0 && dy == 0))
        return;
    Rect from = bounds_;
    if (from.empty())
        return;
    /* A copy of the part that is in, then cleared and put back moved. */
    unsigned char* t = (unsigned char*)malloc((size_t)from.w * from.h);
    if (!t)
        return;
    for (int y = 0; y < from.h; y++) {
        memcpy(t + (size_t)y * from.w, row(from.y + y) + from.x, (size_t)from.w);
        memset(row(from.y + y) + from.x, 0, (size_t)from.w);
    }
    bounds_ = Rect();
    for (int y = 0; y < from.h; y++) {
        int ny = from.y + y + dy;
        if (ny < 0 || ny >= h_)
            continue;
        const unsigned char* src = t + (size_t)y * from.w;
        unsigned char* dst = row(ny);
        for (int x = 0; x < from.w; x++) {
            int nx = from.x + x + dx;
            if (nx >= 0 && nx < w_ && src[x])
                dst[nx] = src[x];
        }
    }
    Rect b(from.x + dx, from.y + dy, from.w, from.h);
    b.clip(Rect(0, 0, w_, h_));
    bounds_ = b;
    free(t);
}

void Mask::grow(int n)
{
    Mask t;
    for (int k = 0; k < n; k++) {
        if (!t.copy(*this))
            return;
        Rect b = bounds_;
        b = Rect(b.x - 1, b.y - 1, b.w + 2, b.h + 2);
        b.clip(Rect(0, 0, w_, h_));
        for (int y = b.y; y < b.y + b.h; y++)
            for (int x = b.x; x < b.x + b.w; x++) {
                int best = t.at(x, y);
                for (int dy = -1; dy <= 1; dy++)
                    for (int dx = -1; dx <= 1; dx++) {
                        int v = t.at(x + dx, y + dy);
                        if (v > best)
                            best = v;
                    }
                if (best)
                    set(x, y, (unsigned char)best);
            }
    }
}

void Mask::shrink(int n)
{
    Mask t;
    for (int k = 0; k < n; k++) {
        if (!t.copy(*this))
            return;
        Rect b = bounds_;
        for (int y = b.y; y < b.y + b.h; y++)
            for (int x = b.x; x < b.x + b.w; x++) {
                int least = t.at(x, y);
                for (int dy = -1; dy <= 1 && least; dy++)
                    for (int dx = -1; dx <= 1; dx++) {
                        int v = t.at(x + dx, y + dy);
                        if (v < least)
                            least = v;
                    }
                m_[(size_t)y * w_ + x] = (unsigned char)least;
            }
    }
    tighten();
}

void Mask::border(int n)
{
    Mask inner;
    if (!inner.copy(*this))
        return;
    inner.shrink(n);
    combine(inner, SEL_SUBTRACT);
}

void line_points(int x0, int y0, int x1, int y1, void (*fn)(int x, int y, void* ctx), void* ctx)
{
    int dx = x1 > x0 ? x1 - x0 : x0 - x1, sx = x0 < x1 ? 1 : -1;
    int dy = y1 > y0 ? y0 - y1 : y1 - y0, sy = y0 < y1 ? 1 : -1;
    int err = dx + dy;
    for (;;) {
        fn(x0, y0, ctx);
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
    }
}

namespace {

struct Pt {
    int x, y;
};

int cmp_pt(const void* a, const void* b)
{
    const Pt* p = (const Pt*)a;
    const Pt* q = (const Pt*)b;
    if (p->y != q->y)
        return p->y - q->y;
    return p->x - q->x;
}

struct PtList {
    Pt* p;
    int n, cap;
};

void pt_add(PtList* l, int x, int y)
{
    if (l->n == l->cap) {
        int nc = l->cap ? l->cap * 2 : 64;
        Pt* np = (Pt*)realloc(l->p, sizeof(Pt) * (size_t)nc);
        if (!np)
            return;
        l->p = np;
        l->cap = nc;
    }
    l->p[l->n].x = x;
    l->p[l->n].y = y;
    l->n++;
}

} /* namespace */

void ellipse_points(int cx, int cy, int rx, int ry, void (*fn)(int x, int y, void* ctx), void* ctx)
{
    if (rx < 0)
        rx = -rx;
    if (ry < 0)
        ry = -ry;
    if (rx == 0 || ry == 0) {
        line_points(cx - rx, cy - ry, cx + rx, cy + ry, fn, ctx);
        return;
    }
    /* The first quadrant (Kennedy's midpoint algorithm, in doubles for
     * large radii: the values stay whole and below 2^53), then mirrored. */
    PtList q = { 0, 0, 0 };
    double a2 = (double)rx * rx, b2 = (double)ry * ry;
    double two_a2 = 2 * a2, two_b2 = 2 * b2;
    double x = rx, y = 0;
    double xc = b2 * (1 - 2.0 * rx), yc = a2, err = 0;
    double stopx = two_b2 * rx, stopy = 0;
    while (stopx >= stopy) {
        pt_add(&q, (int)x, (int)y);
        y++;
        stopy += two_a2;
        err += yc;
        yc += two_a2;
        if (2 * err + xc > 0) {
            x--;
            stopx -= two_b2;
            err += xc;
            xc += two_b2;
        }
    }
    x = 0;
    y = ry;
    xc = b2;
    yc = a2 * (1 - 2.0 * ry);
    err = 0;
    stopx = 0;
    stopy = two_a2 * ry;
    while (stopx <= stopy) {
        pt_add(&q, (int)x, (int)y);
        x++;
        stopx += two_b2;
        err += xc;
        xc += two_b2;
        if (2 * err + yc > 0) {
            y--;
            stopy -= two_a2;
            err += yc;
            yc += two_a2;
        }
    }
    qsort(q.p, (size_t)q.n, sizeof(Pt), cmp_pt);
    for (int i = 0; i < q.n; i++) {
        if (i > 0 && q.p[i].x == q.p[i - 1].x && q.p[i].y == q.p[i - 1].y)
            continue;
        int px = q.p[i].x, py = q.p[i].y;
        fn(cx + px, cy + py, ctx);
        if (px)
            fn(cx - px, cy + py, ctx);
        if (py)
            fn(cx + px, cy - py, ctx);
        if (px && py)
            fn(cx - px, cy - py, ctx);
    }
    free(q.p);
}

void mask_rect(Mask* m, const Rect& rr)
{
    m->clear();
    Rect r = rr;
    r.clip(Rect(0, 0, m->width(), m->height()));
    for (int y = r.y; y < r.y + r.h; y++)
        memset(m->row(y) + r.x, 255, (size_t)r.w);
    if (!r.empty()) {
        m->set(r.x, r.y, 255);
        m->set(r.x + r.w - 1, r.y + r.h - 1, 255);
    }
}

namespace {

/* Each row's leftmost and rightmost outline point, then the span
 * between them. */
struct Spans {
    int y0, n;
    int* lo;
    int* hi;
};

void span_point(int x, int y, void* ctx)
{
    Spans* s = (Spans*)ctx;
    int i = y - s->y0;
    if (i < 0 || i >= s->n)
        return;
    if (x < s->lo[i])
        s->lo[i] = x;
    if (x > s->hi[i])
        s->hi[i] = x;
}

void set_point(int x, int y, void* ctx)
{
    ((Mask*)ctx)->set(x, y, 255);
}

} /* namespace */

void mask_ellipse(Mask* m, int cx, int cy, int rx, int ry)
{
    m->clear();
    if (rx < 0)
        rx = -rx;
    if (ry < 0)
        ry = -ry;
    Spans s;
    s.y0 = cy - ry;
    s.n = 2 * ry + 1;
    s.lo = (int*)malloc(sizeof(int) * (size_t)s.n);
    s.hi = (int*)malloc(sizeof(int) * (size_t)s.n);
    if (!s.lo || !s.hi) {
        free(s.lo);
        free(s.hi);
        return;
    }
    for (int i = 0; i < s.n; i++) {
        s.lo[i] = 0x7fffffff;
        s.hi[i] = -0x7fffffff;
    }
    ellipse_points(cx, cy, rx, ry, span_point, &s);
    for (int i = 0; i < s.n; i++)
        for (int x = s.lo[i]; x <= s.hi[i]; x++)
            m->set(x, s.y0 + i, 255);
    free(s.lo);
    free(s.hi);
}

void mask_polygon(Mask* m, const int* xy, int n)
{
    m->clear();
    if (n <= 0)
        return;
    int ymin = xy[1], ymax = xy[1];
    for (int i = 1; i < n; i++) {
        if (xy[i * 2 + 1] < ymin)
            ymin = xy[i * 2 + 1];
        if (xy[i * 2 + 1] > ymax)
            ymax = xy[i * 2 + 1];
    }
    if (ymin < 0)
        ymin = 0;
    if (ymax >= m->height())
        ymax = m->height() - 1;
    double* xs = (double*)malloc(sizeof(double) * (size_t)(n + 1));
    if (!xs)
        return;
    for (int y = ymin; y <= ymax; y++) {
        double cy = y + 0.5;
        int k = 0;
        for (int i = 0; i < n; i++) {
            double x0 = xy[i * 2] + 0.5, y0 = xy[i * 2 + 1] + 0.5;
            int j = (i + 1) % n;
            double x1 = xy[j * 2] + 0.5, y1 = xy[j * 2 + 1] + 0.5;
            if ((y0 <= cy && y1 > cy) || (y1 <= cy && y0 > cy))
                xs[k++] = x0 + (cy - y0) * (x1 - x0) / (y1 - y0);
        }
        /* Few crossings: a simple sort. */
        for (int a = 1; a < k; a++)
            for (int b = a; b > 0 && xs[b - 1] > xs[b]; b--) {
                double t = xs[b];
                xs[b] = xs[b - 1];
                xs[b - 1] = t;
            }
        for (int a = 0; a + 1 < k; a += 2)
            for (int x = (int)(xs[a] - 0.5 + 0.999999); x + 0.5 < xs[a + 1]; x++)
                m->set(x, y, 255);
    }
    free(xs);
    for (int i = 0; i < n; i++) {
        int j = (i + 1) % n;
        line_points(xy[i * 2], xy[i * 2 + 1], xy[j * 2], xy[j * 2 + 1], set_point, m);
    }
}

namespace {

struct Similar {
    const Picture* p;
    const Layer* l;
    int bpp, tol;
    unsigned char want[4];
};

void ref_pixel(const Similar& s, int x, int y, unsigned char* px)
{
    if (s.l)
        memcpy(px, s.l->at(x, y), (size_t)s.bpp);
    else
        s.p->composite_pixel(x, y, px);
}

bool like(const Similar& s, int x, int y)
{
    unsigned char px[4];
    ref_pixel(s, x, y, px);
    if (s.bpp == 2) {
        if (!px[1] || !s.want[1])
            return !px[1] && !s.want[1];        /* clear is like clear */
        return px[0] == s.want[0];
    }
    if (!px[3] || !s.want[3])
        return px[3] <= s.tol && s.want[3] <= s.tol;
    for (int k = 0; k < 4; k++) {
        int d = px[k] - s.want[k];
        if (d < -s.tol || d > s.tol)
            return false;
    }
    return true;
}

} /* namespace */

void mask_similar(Mask* m, const Picture& p, const Layer* l, int x, int y, int tolerance,
                  bool contiguous, const Rect* within)
{
    m->clear();
    Rect b(0, 0, m->width(), m->height());
    if (within)
        b.clip(*within);
    if (!b.contains(x, y))
        return;
    const int x0 = b.x, y0 = b.y, w = b.x + b.w, h = b.y + b.h;
    Similar s;
    s.p = &p;
    s.l = l;
    s.bpp = p.bpp();
    s.tol = tolerance;
    ref_pixel(s, x, y, s.want);
    if (!contiguous) {
        for (int yy = y0; yy < h; yy++)
            for (int xx = x0; xx < w; xx++)
                if (like(s, xx, yy))
                    m->set(xx, yy, 255);
        return;
    }
    /* Spans: fill a run, then seed the rows above and below. */
    PtList stack = { 0, 0, 0 };
    pt_add(&stack, x, y);
    while (stack.n > 0) {
        Pt pt = stack.p[--stack.n];
        if (m->at(pt.x, pt.y) || !like(s, pt.x, pt.y))
            continue;
        int xl = pt.x, xr = pt.x;
        while (xl > x0 && !m->at(xl - 1, pt.y) && like(s, xl - 1, pt.y))
            xl--;
        while (xr < w - 1 && !m->at(xr + 1, pt.y) && like(s, xr + 1, pt.y))
            xr++;
        for (int xx = xl; xx <= xr; xx++)
            m->set(xx, pt.y, 255);
        for (int dy = -1; dy <= 1; dy += 2) {
            int ny = pt.y + dy;
            if (ny < y0 || ny >= h)
                continue;
            bool in = false;
            for (int xx = xl; xx <= xr; xx++) {
                bool ok = !m->at(xx, ny) && like(s, xx, ny);
                if (ok && !in)
                    pt_add(&stack, xx, ny);
                in = ok;
            }
        }
    }
    free(stack.p);
}

void mask_opaque(Mask* m, const Layer& l)
{
    m->clear();
    int a = l.bpp() - 1;
    for (int y = 0; y < m->height() && y < l.height(); y++)
        for (int x = 0; x < m->width() && x < l.width(); x++) {
            int v = l.at(x, y)[a];
            if (v)
                m->set(x, y, (unsigned char)(l.bpp() == 2 ? 255 : v));
        }
}

} /* namespace ttrp */
