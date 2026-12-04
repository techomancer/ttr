/*
 * ttrp's core (ttrp/DESIGN.md sections 3 to 5): the types every part of
 * the picture shares. The core has no X and no Motif; the window
 * (milestone 3) draws what it computes, and test/test_core.cpp drives it
 * without a display.
 */
#ifndef TTRP_CORE_H
#define TTRP_CORE_H

namespace ttrp {

/* A picture's mode (section 3.1). Indexed pixels are two bytes, the
 * palette index and coverage (0 clear, 255 shown), so a layer's clear
 * pixels do not depend on the palette; RGB pixels are four, R G B A,
 * alpha straight. */
enum Mode {
    MODE_INDEXED,
    MODE_RGB
};

inline int mode_bpp(Mode m)
{
    return m == MODE_INDEXED ? 2 : 4;
}

/* A pixel of either mode: v[0] the index (indexed) or R G B, v[bpp-1]
 * the alpha. */
struct Pixel {
    unsigned char v[4];
};

struct Rect {
    int x, y, w, h;
    Rect() : x(0), y(0), w(0), h(0) {}
    Rect(int ax, int ay, int aw, int ah) : x(ax), y(ay), w(aw), h(ah) {}
    bool empty() const { return w <= 0 || h <= 0; }
    bool contains(int px, int py) const { return px >= x && py >= y && px < x + w && py < y + h; }
    /* The smallest rectangle holding both (an empty one adds nothing). */
    void unite(const Rect& o);
    /* The part inside o. */
    void clip(const Rect& o);
    /* Grown to hold the pixel. */
    void add(int px, int py)
    {
        if (!contains(px, py))
            unite(Rect(px, py, 1, 1));
    }
};

/* Tiles are k_tile x k_tile pixels (section 3.2). */
const int k_tile = 64;
const int k_max_side = 16384;

} /* namespace ttrp */

#endif
