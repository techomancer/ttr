/*
 * A layer's pixels in tiles (ttrp/DESIGN.md section 3.2): k_tile x k_tile
 * each, absent where all clear, shared by reference count so that undo
 * keeps old tiles instead of copying layers.
 */
#ifndef TTRP_LAYER_H
#define TTRP_LAYER_H

#include "core.h"

namespace ttrp {

class Undo;

/* A tile: a reference count and k_tile * k_tile pixels of the layer's
 * mode. */
struct Tile {
    int refs;
    unsigned char px[1];        /* allocated to k_tile * k_tile * bpp */
};

Tile* tile_new(int bpp);        /* clear, one reference; 0 if out of memory */
Tile* tile_copy(const Tile* t, int bpp);
void tile_ref(Tile* t);
void tile_unref(Tile* t);       /* 0 is fine */
/* Where tiles a and b (0: clear) differ in rows y0 to y1 - 1: the
 * bounding box, in the tile's pixels (empty: nowhere). */
Rect tile_diff(const Tile* a, const Tile* b, int bpp, int y0, int y1);

/* How a layer combines with what is below (section 7). */
enum Blend {
    BLEND_NORMAL,
    BLEND_MULTIPLY,
    BLEND_SCREEN,
    BLEND_OVERLAY,
    BLEND_ADD,
    BLEND_LIGHTEN,
    BLEND_DARKEN,
    BLEND_COUNT
};

/* What the Layers pane offers as one choice, "combine" (section 7):
 * normal, the screen door, or a blend mode (RGB pictures). */
enum {
    COMBINE_NORMAL,
    COMBINE_DOOR,
    COMBINE_BLEND,              /* + Blend - 1: multiply and on */
    COMBINE_COUNT = COMBINE_BLEND + BLEND_COUNT - 1
};
const char* combine_label(int c);

class Layer {
public:
    Layer();

    /* Shared by the picture and by undo records: ref() and unref(),
     * which deletes it at 0. */
    void ref() { refs_++; }
    void unref();

    bool create(int w, int h, Mode m);
    int width() const { return w_; }
    int height() const { return h_; }
    Mode mode() const { return mode_; }
    int bpp() const { return bpp_; }
    int tiles_x() const { return tx_; }
    int tiles_y() const { return ty_; }
    int ntiles() const { return tx_ * ty_; }

    /* The pixel at x, y: a pointer to bpp bytes, all 0 outside or where
     * there is no tile. Valid until the layer is written. */
    const unsigned char* at(int x, int y) const;
    /* The pixels from x, y on to the end of their tile's row (inside):
     * a pointer to them, or 0 where there is no tile (all clear), and
     * how many in *n (at most max). */
    const unsigned char* span(int x, int y, int max, int* n) const;
    /* The pixel made writable: its tile is copied if it is shared, made
     * if absent, and given to u (if any) the first time in u's current
     * step. 0 outside, or out of memory. */
    unsigned char* put(int x, int y, Undo* u);

    Tile* tile(int i) const { return tiles_[i]; }
    /* Replace tile i, taking over the reference; returns the old one,
     * whose reference the caller now holds. */
    Tile* swap_tile(int i, Tile* t);
    /* The tile index's rectangle in the layer. */
    Rect tile_rect(int i) const;
    /* Forget all-clear tiles in r (after a stroke): memory, and an empty
     * layer stays empty. Not recorded: the pixels do not change. */
    void compact(const Rect& r);
    /* Bytes held in tiles. */
    long bytes() const;

    /* Properties. */
    char name[64];
    bool visible, locked, lock_alpha;
    int opacity;                /* 0 to 255 */
    int blend;                  /* Blend (RGB pictures only) */
    bool screendoor;            /* opacity as an ordered dither */
    int combine() const;
    void set_combine(int c);

    /* The undo step that last saved each tile (Undo's serial). */
    unsigned* stamp;

private:
    ~Layer();
    Layer(const Layer&);
    Layer& operator=(const Layer&);

    int refs_;
    int w_, h_, tx_, ty_, bpp_;
    Mode mode_;
    Tile** tiles_;
};

} /* namespace ttrp */

#endif
