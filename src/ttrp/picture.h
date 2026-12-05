/*
 * A picture (ttrp/DESIGN.md section 3): its mode and size, the palette
 * and its ranges, the sprite grid, the layers (bottom first) and undo.
 * Changes go through undo: the callers open a step (undo.begin) around
 * them; the layer operations here record themselves.
 */
#ifndef TTRP_PICTURE_H
#define TTRP_PICTURE_H

#include "core.h"
#include "layer.h"
#include "undo.h"

#include "../../ti/ti.h"
#include "../core/vector.h"

#include <stddef.h>

namespace ttrp {

/* The palette and its ranges: what undo saves together. In an RGB
 * picture the palette is the swatches, and ranges work the same. */
struct Colors {
    ti::Palette pal;
    int nranges;
    ti::Range ranges[ti::k_max_ranges];
    Colors() : nranges(0) {}
    /* The range entry i is in, or -1. */
    int range_of(int i) const;
    /* Colour cycling, secs after it began: each range's step (0 to its
     * length less one) into steps[k_max_ranges]; true if any range
     * cycles. */
    bool cycle_steps(double secs, int* steps) const;
    /* The palette as cycling shows it at those steps: each active
     * range's colours moved up (down when reverse) by its step. */
    void cycled(const int* steps, Colors* out) const;
};

/* Same palette and ranges. */
bool same_colors(const Colors& a, const Colors& b);

/* The sprite grid (section 6.1); w == 0: none. */
struct Grid {
    int w, h, x, y, gap_x, gap_y;
    Grid() : w(0), h(0), x(0), y(0), gap_x(0), gap_y(0) {}
    bool on() const { return w > 0 && h > 0; }
    /* The cell (column, row) holding pixel px, py; false in a gap or
     * outside. */
    bool cell_at(int px, int py, int* col, int* row) const;
    Rect cell(int col, int row) const;
    /* The whole cells a picture of pw x ph holds, across and down. */
    int cols(int pw) const;
    int rows(int ph) const;
    /* "16x16+0+0 gap 0x0", as PNG files keep it (tEXt ttrp:grid), and
     * back (false if s is not one). */
    void format(char* buf) const;
    bool parse(const char* s);
};

/* ttrp's default palette: 16 greys, then 15 hues of 16 shades, each a
 * range, dark to light. */
void default_colors(Colors* c);

/* A screen door's threshold at x, y (Bayer 4 x 4): a pixel of opacity o
 * shows where o > threshold. */
int screendoor_threshold(int x, int y);

class Picture {
public:
    Picture();
    ~Picture();

    /* A new picture: one clear layer, the default palette. */
    bool create(int w, int h, Mode m);
    /* From a decoded file (its pixels taken): indexed files keep their
     * palette and ranges; pixels whose palette entry has no alpha are
     * clear. */
    bool load(ti::Picture& p, const ti::Info& info, char* err, size_t errlen);
    /* The shown layers flattened, as a file holds them. Indexed: clear
     * pixels take the palette's first fully transparent entry, which is
     * added if there is none and room; warn says what had to give. */
    bool flatten(ti::Picture* out, char* warn, size_t warnlen) const;

    int width() const { return w_; }
    int height() const { return h_; }
    Mode mode() const { return mode_; }
    int bpp() const { return mode_bpp(mode_); }
    Rect bounds() const { return Rect(0, 0, w_, h_); }

    Colors colors;
    Grid grid;
    int aspect_x, aspect_y;     /* the pixel's shape; 0: square */
    Undo undo;

    int nlayers() const { return layers_.size(); }
    Layer* layer(int i) const { return layers_[i]; }
    int current() const { return current_; }
    Layer* cur() const { return layers_[current_]; }
    /* Recorded (save_layers): */
    void set_current(int i);
    Layer* add_layer(int at, const char* name);         /* clear; becomes current */
    Layer* duplicate_layer(int i);
    bool delete_layer(int i);                           /* not the last one */
    void move_layer(int from, int to);
    bool merge_down(int i);                             /* into i - 1 */
    bool flatten_layers();

    /* RGB pictures: a palette of at most n colours (Wu's) for the opaque
     * pixels (alpha 128 and more) of every layer; *exact if they are the
     * colours themselves (no more than n). */
    bool quantize(int n, ti::Palette* out, bool* exact) const;
    /* The picture in mode m, as one recorded change (in a step): to RGB,
     * each pixel its entry's colour and alpha; to indexed, each layer
     * mapped to c's palette with a dither (ti::Dither), alpha under 128
     * clear. c becomes the picture's palette and ranges. False if out of
     * memory, with nothing changed. */
    bool change_mode(Mode m, const Colors& c, int dither);

    /* What the shown layers make of rectangle r, into out (stride bytes
     * a row): RGBA, through the palette in an indexed picture. */
    void composite(const Rect& r, unsigned char* out, int stride) const;
    /* Indexed pictures: index and coverage, 2 bytes a pixel. */
    void composite_index(const Rect& r, unsigned char* out, int stride) const;
    /* One pixel of the composite, in the picture's mode. */
    void composite_pixel(int x, int y, unsigned char* px) const;

    /* For Undo: the layer list and current layer. */
    ttr::Vector<Layer*>& layer_list() { return layers_; }
    void set_current_raw(int i) { current_ = i; }
    void set_mode_raw(Mode m) { mode_ = m; }

private:
    Picture(const Picture&);
    Picture& operator=(const Picture&);

    void release();

    int w_, h_;
    Mode mode_;
    ttr::Vector<Layer*> layers_;
    int current_;
};

/* Blend mode name ("normal", "multiply", ...), and back (-1 unknown). */
const char* blend_name(int b);
int blend_of(const char* name);

} /* namespace ttrp */

#endif
