/* Brushes (brush.h). */
#include "brush.h"
#include "mask.h"
#include "paint.h"
#include "picture.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

namespace ttrp {

namespace {

const unsigned char k_clear[4] = { 0, 0, 0, 0 };

} /* namespace */

Brush::Brush()
    : mode_(MODE_INDEXED), w_(0), h_(0), hx_(0), hy_(0), px_(0), shape_(true),
      kind_(SHAPE_ROUND), size_(1)
{
}

Brush::~Brush()
{
    free(px_);
}

bool Brush::alloc(int w, int h, Mode m)
{
    if (w <= 0 || h <= 0 || w > k_max_side || h > k_max_side)
        return false;
    unsigned char* p = (unsigned char*)calloc((size_t)w * h, (size_t)mode_bpp(m));
    if (!p)
        return false;
    free(px_);
    px_ = p;
    w_ = w;
    h_ = h;
    mode_ = m;
    return true;
}

bool Brush::copy(const Brush& o)
{
    if (&o == this)
        return true;
    if (!alloc(o.w_, o.h_, o.mode_))
        return false;
    memcpy(px_, o.px_, (size_t)w_ * h_ * bpp());
    hx_ = o.hx_;
    hy_ = o.hy_;
    shape_ = o.shape_;
    kind_ = o.kind_;
    size_ = o.size_;
    return true;
}

const unsigned char* Brush::at(int x, int y) const
{
    if (x < 0 || y < 0 || x >= w_ || y >= h_ || !px_)
        return k_clear;
    return px_ + ((size_t)y * w_ + x) * bpp();
}

bool Brush::builtin(int shape, int size, Mode m)
{
    if (size < 1)
        size = 1;
    if (size > 32)
        size = 32;
    if (!alloc(size, size, m))
        return false;
    int a = bpp() - 1;
    double c = (size - 1) / 2.0;
    /* Round: inside a circle a little smaller than the square, so that
     * 3 is a plus and 5 a rounded square, as pixel brushes are drawn. */
    double r2 = (size / 2.0) * (size / 2.0) - size / 8.0;
    for (int y = 0; y < size; y++)
        for (int x = 0; x < size; x++) {
            bool in;
            if (shape == SHAPE_SQUARE)
                in = true;
            else if (shape == SHAPE_DITHER)
                in = ((x + y) & 1) == 0;
            else
                in = (x - c) * (x - c) + (y - c) * (y - c) <= r2 || size <= 2;
            px_[((size_t)y * size + x) * bpp() + a] = in ? 255 : 0;
        }
    hx_ = (size - 1) / 2;
    hy_ = (size - 1) / 2;
    shape_ = true;
    kind_ = shape;
    size_ = size;
    return true;
}

bool Brush::cut(const Picture& p, const Layer* l, const Rect& rr, const Mask* sel)
{
    Rect r = rr;
    r.clip(p.bounds());
    if (r.empty() || !alloc(r.w, r.h, p.mode()))
        return false;
    int b = bpp();
    for (int y = 0; y < r.h; y++)
        for (int x = 0; x < r.w; x++) {
            unsigned char* d = px_ + ((size_t)y * w_ + x) * b;
            if (sel && !sel->at(r.x + x, r.y + y))
                continue;
            if (l)
                memcpy(d, l->at(r.x + x, r.y + y), (size_t)b);
            else
                p.composite_pixel(r.x + x, r.y + y, d);
            if (sel && b == 4)
                d[3] = (unsigned char)(d[3] * sel->at(r.x + x, r.y + y) / 255);
        }
    hx_ = r.w / 2;
    hy_ = r.h / 2;
    shape_ = false;
    size_ = 0;
    return true;
}

bool Brush::blank(int w, int h, Mode m)
{
    if (!alloc(w, h, m))
        return false;
    hx_ = w / 2;
    hy_ = h / 2;
    shape_ = false;
    size_ = 0;
    return true;
}

unsigned char* Brush::pixel(int x, int y)
{
    if (x < 0 || y < 0 || x >= w_ || y >= h_ || !px_)
        return 0;
    return px_ + ((size_t)y * w_ + x) * bpp();
}

bool Brush::convert(Mode m, const Colors& from, const Colors& to)
{
    if (!px_)
        return true;
    if (m == MODE_RGB && mode_ == MODE_RGB)
        return true;
    if (m == MODE_INDEXED && mode_ == MODE_INDEXED &&
        memcmp(from.pal.c, to.pal.c, sizeof(from.pal.c)) == 0)
        return true;
    int ob = mode_bpp(m);
    unsigned char* np = (unsigned char*)calloc((size_t)w_ * h_, (size_t)ob);
    if (!np)
        return false;
    /* Each source colour's nearest entry once (indexed to indexed). */
    int map[256];
    for (int i = 0; i < 256; i++)
        map[i] = -1;
    int hi = to.pal.n > 0 ? to.pal.n - 1 : 255;
    int b = bpp();
    for (size_t i = 0; i < (size_t)w_ * h_; i++) {
        const unsigned char* sp = px_ + i * b;
        unsigned char* dp = np + i * ob;
        if (!sp[b - 1])
            continue;
        if (m == MODE_RGB) {
            /* Indexed to RGB. */
            memcpy(dp, from.pal.c[sp[0]], 4);
            continue;
        }
        if (mode_ == MODE_INDEXED) {
            int k = sp[0];
            if (map[k] < 0) {
                const unsigned char* e = from.pal.c[k];
                map[k] = nearest_entry(to, e[0], e[1], e[2], 0, hi);
            }
            dp[0] = (unsigned char)map[k];
            dp[1] = 255;
        } else if (sp[3] >= 128) {
            dp[0] = (unsigned char)nearest_entry(to, sp[0], sp[1], sp[2], 0, hi);
            dp[1] = 255;
        }
    }
    free(px_);
    px_ = np;
    mode_ = m;
    return true;
}

bool Brush::to_picture(Picture* out, const Colors& c) const
{
    if (!px_ || !out->create(w_, h_, mode_))
        return false;
    out->colors = c;
    out->undo.clear();
    Layer* l = out->cur();
    int b = bpp();
    for (int y = 0; y < h_; y++)
        for (int x = 0; x < w_; x++) {
            const unsigned char* sp = at(x, y);
            if (!sp[b - 1])
                continue;
            unsigned char* d = l->put(x, y, 0);
            if (!d)
                return false;
            memcpy(d, sp, (size_t)b);
        }
    return true;
}

void Brush::flip_x()
{
    int b = bpp();
    for (int y = 0; y < h_; y++)
        for (int x = 0; x < w_ / 2; x++) {
            unsigned char* p = px_ + ((size_t)y * w_ + x) * b;
            unsigned char* q = px_ + ((size_t)y * w_ + (w_ - 1 - x)) * b;
            for (int k = 0; k < b; k++) {
                unsigned char t = p[k];
                p[k] = q[k];
                q[k] = t;
            }
        }
    hx_ = w_ - 1 - hx_;
}

void Brush::flip_y()
{
    int b = bpp();
    size_t row = (size_t)w_ * b;
    unsigned char* t = (unsigned char*)malloc(row);
    if (!t)
        return;
    for (int y = 0; y < h_ / 2; y++) {
        memcpy(t, px_ + y * row, row);
        memcpy(px_ + y * row, px_ + (h_ - 1 - y) * row, row);
        memcpy(px_ + (h_ - 1 - y) * row, t, row);
    }
    free(t);
    hy_ = h_ - 1 - hy_;
}

bool Brush::rotate90()
{
    int b = bpp();
    unsigned char* n = (unsigned char*)malloc((size_t)w_ * h_ * b);
    if (!n)
        return false;
    /* (x, y) goes to (h - 1 - y, x) in a brush h wide and w tall. */
    for (int y = 0; y < h_; y++)
        for (int x = 0; x < w_; x++)
            memcpy(n + ((size_t)x * h_ + (h_ - 1 - y)) * b, px_ + ((size_t)y * w_ + x) * b,
                   (size_t)b);
    free(px_);
    px_ = n;
    int ohx = hx_;
    hx_ = h_ - 1 - hy_;
    hy_ = ohx;
    int t = w_;
    w_ = h_;
    h_ = t;
    size_ = 0;
    return true;
}

bool Brush::rotate(double degrees)
{
    double a = degrees * 3.14159265358979323846 / 180.0;
    double ca = cos(a), sa = sin(a);
    double cx = (w_ - 1) / 2.0, cy = (h_ - 1) / 2.0;
    /* The rotated corners give the new size. */
    double hw = (fabs(ca) * w_ + fabs(sa) * h_) / 2, hh = (fabs(sa) * w_ + fabs(ca) * h_) / 2;
    int nw = (int)ceil(hw * 2 - 0.001), nh = (int)ceil(hh * 2 - 0.001);
    if (nw < 1)
        nw = 1;
    if (nh < 1)
        nh = 1;
    int b = bpp();
    unsigned char* n = (unsigned char*)calloc((size_t)nw * nh, (size_t)b);
    if (!n)
        return false;
    double ncx = (nw - 1) / 2.0, ncy = (nh - 1) / 2.0;
    for (int y = 0; y < nh; y++)
        for (int x = 0; x < nw; x++) {
            /* Inverse map to the source. */
            double dx = x - ncx, dy = y - ncy;
            double sx = ca * dx + sa * dy + cx, sy = -sa * dx + ca * dy + cy;
            int ix = (int)floor(sx + 0.5), iy = (int)floor(sy + 0.5);
            if (ix >= 0 && iy >= 0 && ix < w_ && iy < h_)
                memcpy(n + ((size_t)y * nw + x) * b, px_ + ((size_t)iy * w_ + ix) * b, (size_t)b);
        }
    double hdx = hx_ - cx, hdy = hy_ - cy;
    hx_ = (int)floor(ca * hdx - sa * hdy + ncx + 0.5);
    hy_ = (int)floor(sa * hdx + ca * hdy + ncy + 0.5);
    free(px_);
    px_ = n;
    w_ = nw;
    h_ = nh;
    size_ = 0;
    return true;
}

bool Brush::scale(int nw, int nh)
{
    if (nw < 1)
        nw = 1;
    if (nh < 1)
        nh = 1;
    if (nw > k_max_side || nh > k_max_side)
        return false;
    int b = bpp();
    unsigned char* n = (unsigned char*)malloc((size_t)nw * nh * b);
    if (!n)
        return false;
    for (int y = 0; y < nh; y++) {
        int sy = (int)((long)y * h_ / nh);
        for (int x = 0; x < nw; x++) {
            int sx = (int)((long)x * w_ / nw);
            memcpy(n + ((size_t)y * nw + x) * b, px_ + ((size_t)sy * w_ + sx) * b, (size_t)b);
        }
    }
    hx_ = (int)((long)hx_ * nw / w_);
    hy_ = (int)((long)hy_ * nh / h_);
    size_ = 0;
    free(px_);
    px_ = n;
    w_ = nw;
    h_ = nh;
    return true;
}

bool Brush::outline(const unsigned char* colour)
{
    int b = bpp(), a = b - 1;
    int nw = w_ + 2, nh = h_ + 2;
    unsigned char* n = (unsigned char*)calloc((size_t)nw * nh, (size_t)b);
    if (!n)
        return false;
    for (int y = 0; y < nh; y++)
        for (int x = 0; x < nw; x++) {
            unsigned char* d = n + ((size_t)y * nw + x) * b;
            const unsigned char* s = at(x - 1, y - 1);
            if (s[a]) {
                memcpy(d, s, (size_t)b);
                continue;
            }
            if (covers(x - 2, y - 1) || covers(x, y - 1) || covers(x - 1, y - 2) ||
                covers(x - 1, y)) {
                memcpy(d, colour, (size_t)b);
                d[a] = 255;
            }
        }
    free(px_);
    px_ = n;
    w_ = nw;
    h_ = nh;
    hx_++;
    hy_++;
    size_ = 0;
    return true;
}

void Brush::trim()
{
    int b = bpp(), a = b - 1;
    unsigned char* edge = (unsigned char*)calloc((size_t)w_ * h_, 1);
    if (!edge)
        return;
    for (int y = 0; y < h_; y++)
        for (int x = 0; x < w_; x++)
            if (covers(x, y) &&
                (!covers(x - 1, y) || !covers(x + 1, y) || !covers(x, y - 1) || !covers(x, y + 1)))
                edge[(size_t)y * w_ + x] = 1;
    for (size_t i = 0; i < (size_t)w_ * h_; i++)
        if (edge[i])
            memset(px_ + i * b, 0, (size_t)b), px_[i * b + a] = 0;
    free(edge);
}

} /* namespace ttrp */
