/*
 * Painting (ttrp/DESIGN.md section 4): what a tool does to the current
 * layer. A Painter is made for one stroke: begin() opens an undo step,
 * the calls paint dabs of the brush (with symmetry, in the drawing
 * mode) or fill areas, and end() closes the step. Every pixel written
 * goes through one place, which keeps to the selection, the layer's lock
 * and lock alpha, and the opacity.
 */
#ifndef TTRP_PAINT_H
#define TTRP_PAINT_H

#include "brush.h"
#include "core.h"
#include "mask.h"

namespace ttrp {

class Picture;
class Layer;
struct Colors;

/* F1 to F8 (section 4.2). */
enum DrawMode {
    DM_MATTE,
    DM_COLOR,
    DM_REPLACE,
    DM_SMEAR,
    DM_SHADE,
    DM_BLEND,
    DM_CYCLE,
    DM_SMOOTH,
    DM_COUNT
};
const char* draw_mode_name(int m);
int draw_mode_of(const char* name);

/* Section 4.4. Centres are doubled, so a mirror can fall between two
 * pixels (cx2 odd) or on one (even). */
enum SymKind {
    SYM_NONE,
    SYM_MIRROR,
    SYM_POINT,
    SYM_TILE
};

struct Symmetry {
    int kind;
    bool mirror_x, mirror_y;    /* SYM_MIRROR: left-right, top-bottom, or both */
    int cx2, cy2;               /* SYM_MIRROR and SYM_POINT */
    int order;                  /* SYM_POINT: copies around the centre */
    bool point_mirror;          /* SYM_POINT: each copy mirrored too */
    int tile_w, tile_h;         /* SYM_TILE */
    Symmetry()
        : kind(SYM_NONE), mirror_x(true), mirror_y(false), cx2(0), cy2(0), order(4),
          point_mirror(false), tile_w(16), tile_h(16)
    {
    }
};

/* Section 4.3. */
enum FillKind {
    FILL_SOLID,
    FILL_GRADIENT,
    FILL_PATTERN        /* the brush, tiled */
};

enum GradKind {
    GRAD_HORIZONTAL,
    GRAD_VERTICAL,
    GRAD_LINE,          /* along x0, y0 to x1, y1 */
    GRAD_RADIAL,        /* from x0, y0 out to x1, y1 */
    GRAD_CONTOUR        /* from the edge of the area inwards */
};

enum Dither {
    DITHER_NONE,
    DITHER_ORDERED,     /* Bayer 8 x 8 */
    DITHER_RANDOM
};

struct FillSettings {
    int kind, grad, dither;
    int x0, y0, x1, y1;
    bool from_shown;    /* the area a fill takes: what the picture shows, not the layer */
    int tolerance;      /* RGB fills: the largest difference of a channel */
    FillSettings()
        : kind(FILL_SOLID), grad(GRAD_VERTICAL), dither(DITHER_ORDERED), x0(0), y0(0), x1(0),
          y1(0), from_shown(false), tolerance(0)
    {
    }
};

/* FG or BG: an index in an indexed picture, a colour in an RGB one (the
 * index then is the swatch it came from, or -1), or clear: painting it
 * erases (the index stays, for FG's range). In an indexed picture an
 * entry whose alpha is 0 paints clear too, as files load it. */
struct Colour {
    int index;
    unsigned char rgba[4];
    bool clear;
    Colour() : index(0), clear(false) { rgba[0] = rgba[1] = rgba[2] = 0, rgba[3] = 255; }
};

struct PaintState {
    Colour fg, bg;
    int mode;               /* DrawMode */
    int opacity;            /* RGB: a dab's strength, 1 to 255 */
    int blend;              /* Blend mode: how much of the colour, 0 to 255 */
    bool pixel_perfect;     /* freehand without doubled corners */
    Symmetry sym;
    FillSettings fill;
    const Brush* brush;
    const Mask* selection;  /* 0: none */
    /* The sprite view (section 6.2): only clip is painted (empty: all),
     * and with wrap a dab past one edge comes back at the other, so
     * strokes cross the seams of a tile. */
    Rect clip;
    bool wrap;
    int airbrush_radius, airbrush_dabs;
    unsigned long seed;     /* the airbrush's and random dither's */
    PaintState()
        : mode(DM_MATTE), opacity(255), blend(128), pixel_perfect(false), brush(0),
          selection(0), wrap(false), airbrush_radius(8), airbrush_dabs(6), seed(1)
    {
    }
};

/* The palette entry nearest to r, g, b among low to high. */
int nearest_entry(const Colors& c, int r, int g, int b, int low, int high);

class Painter {
public:
    /* Paints on p's current layer with state st (which must outlive the
     * painter). right: the right button, which paints in BG. */
    Painter(Picture& p, const PaintState& st, bool right);
    ~Painter();

    /* An undo step around the calls; nothing is painted outside one but
     * through the calls' own begin/end when there is none. */
    void begin(const char* name);
    void end();

    /* A dab of the brush with its handle at x, y, and its symmetric
     * copies. */
    void dab(int x, int y);
    /* Dabs along a line; skip_first leaves out the dab at x0, y0 (a
     * stroke's joints). */
    void line(int x0, int y0, int x1, int y1, bool skip_first);
    /* Continuous freehand: a line from the last point (pixel perfect if
     * the state says so). finish() paints the point held back. */
    void freehand(int x, int y);
    void finish();
    void rect(const Rect& r);
    void ellipse(int cx, int cy, int rx, int ry);
    void polygon(const int* xy, int n, bool closed);
    /* DPaint's curve: x0, y0 to x1, y1 bent towards cx, cy (quadratic). */
    void curve(int x0, int y0, int x1, int y1, int cx, int cy);
    void airbrush(int x, int y);

    /* Areas, painted with the fill settings (not the brush). */
    void fill_mask(const Mask& m);
    void fill_rect(const Rect& r);
    void fill_ellipse(int cx, int cy, int rx, int ry);
    void fill_polygon(const int* xy, int n);
    void flood(int x, int y);
    /* The layer (or the selection) to one colour: 'k'. */
    void clear_to(const Colour& c);
    /* The pixels in m (by how much they are in) to c, or clear when c is
     * 0: what a moved selection leaves behind. Not kept to the state's
     * selection. */
    void erase_mask(const Mask& m, const Colour* c);
    /* Brush b's pixels with its top left at x, y, as they are (no mode,
     * no symmetry, no selection), over what is there: a moved selection
     * put down. */
    void stamp(const Brush& b, int x, int y);

    /* The picture area painted so far. */
    Rect dirty() const { return dirty_; }
    /* The area painted since the last call: what a window draws again. */
    Rect take_damage()
    {
        Rect r = damage_;
        damage_ = Rect();
        return r;
    }

private:
    Painter(const Painter&);
    Painter& operator=(const Painter&);

    struct Copy {
        int x, y;
        bool fx, fy;
    };
    int copies(int x, int y, Copy* out, int max) const;
    void dab_one(int x, int y, bool fx, bool fy, int copy);
    void write(int x, int y, const unsigned char* px, int strength, bool replace,
               bool any = false);
    /* n pixels from x, y on (inside the picture) set to px at full
     * strength: write()'s result for an opaque or clear colour with no selection
     * and no alpha lock, a tile at a time. */
    void fill_span(int x, int y, int n, const unsigned char* px);
    void colour_px(const Colour& c, unsigned char* px) const;
    void gradient_px(int x, int y, double t, unsigned char* px);
    unsigned long rnd();
    void emit(int x, int y);
    static void line_cb(int x, int y, void* ctx);
    static void dab_cb(int x, int y, void* ctx);

    Picture& pic_;
    Layer* layer_;
    const PaintState& st_;
    bool right_;
    int bpp_;
    bool open_;                 /* this painter's own undo step */
    Rect dirty_, damage_;
    unsigned long rng_;
    int cycle_;                 /* Cycle: dabs so far */
    /* Smear: where each symmetric copy's last dab was. */
    int smear_x_[64], smear_y_[64];
    bool smear_ok_[64];
    /* Freehand. */
    bool have_last_, have_prev_, have_pend_;
    int last_x_, last_y_, prev_x_, prev_y_, pend_x_, pend_y_;
    bool line_skip_;
};

} /* namespace ttrp */

#endif
