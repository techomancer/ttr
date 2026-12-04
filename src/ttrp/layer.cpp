/* Tiled layers (layer.h). */
#include "layer.h"
#include "undo.h"

#include <stdlib.h>
#include <string.h>

namespace ttrp {

void Rect::unite(const Rect& o)
{
    if (o.empty())
        return;
    if (empty()) {
        *this = o;
        return;
    }
    int x1 = x + w > o.x + o.w ? x + w : o.x + o.w;
    int y1 = y + h > o.y + o.h ? y + h : o.y + o.h;
    x = x < o.x ? x : o.x;
    y = y < o.y ? y : o.y;
    w = x1 - x;
    h = y1 - y;
}

void Rect::clip(const Rect& o)
{
    int x0 = x > o.x ? x : o.x, y0 = y > o.y ? y : o.y;
    int x1 = x + w < o.x + o.w ? x + w : o.x + o.w;
    int y1 = y + h < o.y + o.h ? y + h : o.y + o.h;
    x = x0;
    y = y0;
    w = x1 > x0 ? x1 - x0 : 0;
    h = y1 > y0 ? y1 - y0 : 0;
}

namespace {

const unsigned char k_clear[4] = { 0, 0, 0, 0 };

size_t tile_bytes(int bpp)
{
    return (size_t)k_tile * k_tile * (size_t)bpp;
}

} /* namespace */

Tile* tile_new(int bpp)
{
    Tile* t = (Tile*)calloc(1, sizeof(Tile) + tile_bytes(bpp));
    if (t)
        t->refs = 1;
    return t;
}

Tile* tile_copy(const Tile* s, int bpp)
{
    Tile* t = (Tile*)malloc(sizeof(Tile) + tile_bytes(bpp));
    if (t) {
        memcpy(t->px, s->px, tile_bytes(bpp));
        t->refs = 1;
    }
    return t;
}

void tile_ref(Tile* t)
{
    if (t)
        t->refs++;
}

void tile_unref(Tile* t)
{
    if (t && --t->refs == 0)
        free(t);
}

Layer::Layer()
    : visible(true), locked(false), lock_alpha(false), opacity(255), blend(BLEND_NORMAL),
      screendoor(false), stamp(0), refs_(1), w_(0), h_(0), tx_(0), ty_(0), bpp_(4),
      mode_(MODE_RGB), tiles_(0)
{
    name[0] = 0;
}

Layer::~Layer()
{
    for (int i = 0; i < tx_ * ty_; i++)
        tile_unref(tiles_[i]);
    free(tiles_);
    free(stamp);
}

void Layer::unref()
{
    if (--refs_ == 0)
        delete this;
}

bool Layer::create(int w, int h, Mode m)
{
    if (w <= 0 || h <= 0 || w > k_max_side || h > k_max_side)
        return false;
    for (int i = 0; i < tx_ * ty_; i++)
        tile_unref(tiles_[i]);
    free(tiles_);
    free(stamp);
    w_ = w;
    h_ = h;
    mode_ = m;
    bpp_ = mode_bpp(m);
    tx_ = (w + k_tile - 1) / k_tile;
    ty_ = (h + k_tile - 1) / k_tile;
    tiles_ = (Tile**)calloc((size_t)tx_ * ty_, sizeof(Tile*));
    stamp = (unsigned*)calloc((size_t)tx_ * ty_, sizeof(unsigned));
    if (!tiles_ || !stamp) {
        free(tiles_);
        free(stamp);
        tiles_ = 0;
        stamp = 0;
        tx_ = ty_ = 0;
        return false;
    }
    return true;
}

const unsigned char* Layer::at(int x, int y) const
{
    if (x < 0 || y < 0 || x >= w_ || y >= h_)
        return k_clear;
    const Tile* t = tiles_[(y / k_tile) * tx_ + x / k_tile];
    if (!t)
        return k_clear;
    return t->px + ((size_t)(y % k_tile) * k_tile + (size_t)(x % k_tile)) * bpp_;
}

Rect tile_diff(const Tile* a, const Tile* b, int bpp, int y0, int y1)
{
    Rect r;
    if (a == b)
        return r;
    static const unsigned char zero[k_tile * 4] = { 0 };
    const size_t row = (size_t)k_tile * bpp;
    for (int y = y0; y < y1; y++) {
        const unsigned char* pa = a ? a->px + row * y : zero;
        const unsigned char* pb = b ? b->px + row * y : zero;
        if (memcmp(pa, pb, row) == 0)
            continue;
        int x0 = 0, x1 = k_tile - 1;
        while (memcmp(pa + x0 * bpp, pb + x0 * bpp, (size_t)bpp) == 0)
            x0++;
        while (memcmp(pa + x1 * bpp, pb + x1 * bpp, (size_t)bpp) == 0)
            x1--;
        r.unite(Rect(x0, y, x1 - x0 + 1, 1));
    }
    return r;
}

const unsigned char* Layer::span(int x, int y, int max, int* n) const
{
    int tx = x / k_tile;
    int k = (tx + 1) * k_tile - x;
    if (k > w_ - x)
        k = w_ - x;
    *n = k < max ? k : max;
    const Tile* t = tiles_[(y / k_tile) * tx_ + tx];
    if (!t)
        return 0;
    return t->px + ((size_t)(y % k_tile) * k_tile + (size_t)(x % k_tile)) * bpp_;
}

unsigned char* Layer::put(int x, int y, Undo* u)
{
    if (x < 0 || y < 0 || x >= w_ || y >= h_)
        return 0;
    int i = (y / k_tile) * tx_ + x / k_tile;
    if (u && u->recording() && stamp[i] != u->serial()) {
        u->save_tile(this, i);
        stamp[i] = u->serial();
    }
    Tile* t = tiles_[i];
    if (!t) {
        t = tile_new(bpp_);
        if (!t)
            return 0;
        tiles_[i] = t;
    } else if (t->refs > 1) {
        Tile* c = tile_copy(t, bpp_);
        if (!c)
            return 0;
        tile_unref(t);
        tiles_[i] = t = c;
    }
    return t->px + ((size_t)(y % k_tile) * k_tile + (size_t)(x % k_tile)) * bpp_;
}

Tile* Layer::swap_tile(int i, Tile* t)
{
    Tile* old = tiles_[i];
    tiles_[i] = t;
    return old;
}

Rect Layer::tile_rect(int i) const
{
    int x = (i % tx_) * k_tile, y = (i / tx_) * k_tile;
    Rect r(x, y, k_tile, k_tile);
    r.clip(Rect(0, 0, w_, h_));
    return r;
}

void Layer::compact(const Rect& r)
{
    if (r.empty())
        return;
    int x0 = r.x / k_tile, y0 = r.y / k_tile;
    int x1 = (r.x + r.w - 1) / k_tile, y1 = (r.y + r.h - 1) / k_tile;
    for (int ty = y0 < 0 ? 0 : y0; ty <= y1 && ty < ty_; ty++)
        for (int tx = x0 < 0 ? 0 : x0; tx <= x1 && tx < tx_; tx++) {
            Tile* t = tiles_[ty * tx_ + tx];
            if (!t)
                continue;
            size_t n = (size_t)k_tile * k_tile;
            const unsigned char* p = t->px + bpp_ - 1;
            size_t k = 0;
            while (k < n && !p[k * bpp_])
                k++;
            if (k < n)
                continue;
            /* All clear: and the colour bytes too, so a later read of a
             * clear pixel gives zeros either way. */
            tile_unref(t);
            tiles_[ty * tx_ + tx] = 0;
        }
}

long Layer::bytes() const
{
    long n = 0;
    for (int i = 0; i < tx_ * ty_; i++)
        if (tiles_[i])
            n += (long)tile_bytes(bpp_);
    return n;
}

const char* combine_label(int c)
{
    static const char* const names[COMBINE_COUNT] = { "Normal", "Screen door", "Multiply",
                                                      "Screen", "Overlay", "Add", "Lighten",
                                                      "Darken" };
    return c >= 0 && c < COMBINE_COUNT ? names[c] : names[0];
}

int Layer::combine() const
{
    if (screendoor)
        return COMBINE_DOOR;
    return blend > BLEND_NORMAL && blend < BLEND_COUNT ? COMBINE_BLEND + blend - 1
                                                       : COMBINE_NORMAL;
}

void Layer::set_combine(int c)
{
    screendoor = c == COMBINE_DOOR;
    blend = c >= COMBINE_BLEND && c < COMBINE_COUNT ? c - COMBINE_BLEND + 1 : BLEND_NORMAL;
}

} /* namespace ttrp */
