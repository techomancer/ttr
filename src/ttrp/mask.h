/*
 * Masks (ttrp/DESIGN.md section 5): a byte a pixel, 0 out, 255 in, in
 * between for soft edges in RGB pictures. A selection is one; so is the
 * area a fill or a filled shape covers. The shapes here are the ones the
 * select tools and the filled shapes share.
 */
#ifndef TTRP_MASK_H
#define TTRP_MASK_H

#include "core.h"

#include <stddef.h>

namespace ttrp {

class Picture;
class Layer;

enum SelOp {
    SEL_REPLACE,
    SEL_ADD,
    SEL_SUBTRACT,
    SEL_INTERSECT
};

class Mask {
public:
    Mask();
    ~Mask();

    bool create(int w, int h);          /* all out */
    bool copy(const Mask& o);
    int width() const { return w_; }
    int height() const { return h_; }
    bool valid() const { return m_ != 0; }

    unsigned char at(int x, int y) const
    {
        return x >= 0 && y >= 0 && x < w_ && y < h_ ? m_[(size_t)y * w_ + x] : 0;
    }
    void set(int x, int y, unsigned char v)
    {
        if (x >= 0 && y >= 0 && x < w_ && y < h_) {
            m_[(size_t)y * w_ + x] = v;
            if (v)
                bounds_.add(x, y);
        }
    }
    unsigned char* row(int y) const { return m_ + (size_t)y * w_; }

    /* The pixels in; kept up to date by set() and the operations below
     * (it may be larger than needed after pixels are taken out). */
    Rect bounds() const { return bounds_; }
    bool empty() const;
    /* Bounds shrunk to the pixels that are in. */
    void tighten();

    void clear();
    void fill();
    /* this = this op o (same size). */
    void combine(const Mask& o, SelOp op);
    void invert();
    /* Grown or shrunk by n pixels (8-neighbour steps), or the band of
     * n pixels around the edge inside. */
    void grow(int n);
    void shrink(int n);
    void border(int n);
    /* Moved by dx, dy; what moves off the mask is lost. */
    void translate(int dx, int dy);

private:
    Mask(const Mask&);
    Mask& operator=(const Mask&);

    int w_, h_;
    unsigned char* m_;
    Rect bounds_;
};

/* Shapes into m (cleared first, m's size). Ellipses and circles come
 * from a centre and radii, as the outlines (paint.h) do, so a filled
 * shape covers its outline exactly. */
void mask_rect(Mask* m, const Rect& r);
void mask_ellipse(Mask* m, int cx, int cy, int rx, int ry);
/* xy: n points, x then y; even-odd at pixel centres; the outline's
 * pixels are in too. */
void mask_polygon(Mask* m, const int* xy, int n);
/* The pixels like the one at x, y in the layer (or, when l is 0, in
 * what the picture shows): connected to it (4 neighbours) or anywhere.
 * tolerance: RGB, the largest difference of a channel; indexed pixels
 * must be the same. within: only there (a sprite's cell; 0: all). */
void mask_similar(Mask* m, const Picture& p, const Layer* l, int x, int y, int tolerance,
                  bool contiguous, const Rect* within = 0);
/* The layer's pixels that are not clear. */
void mask_opaque(Mask* m, const Layer& l);

/* The points of an ellipse outline (midpoint algorithm), each once:
 * calls fn(x, y, ctx). */
void ellipse_points(int cx, int cy, int rx, int ry, void (*fn)(int x, int y, void* ctx),
                    void* ctx);
/* The points of a line (Bresenham), from the first to the last. */
void line_points(int x0, int y0, int x1, int y1, void (*fn)(int x, int y, void* ctx), void* ctx);

} /* namespace ttrp */

#endif
