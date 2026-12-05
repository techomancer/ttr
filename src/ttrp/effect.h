/*
 * Effects (ttrp/DESIGN.md section 10): what the Effects menu does to
 * the selection, the sprite view's cell, or the whole current layer.
 *
 * An effect is a class with a name, parameters, and apply(), which
 * makes its output from a rectangle of input pixels. FxRun does the
 * rest, the same for every effect: it takes the input from the layer
 * (with a margin around the region for effects that read past it, such
 * as blur), and puts the output back as one undo step, inside the
 * selection (soft edges blend in RGB), under the layer's alpha lock.
 * Effects that work on colours get RGBA even in an indexed picture, and
 * their output is mapped back to the palette with a dither; the pixels
 * they left alone keep their index. Effects that only compare pixels
 * (outline, Scale2x) work on indices as they are.
 *
 * External effects (extfx.h) are effects too: their output comes from
 * another program, later, and is handed to FxRun::commit the same way.
 * The core has no X.
 */
#ifndef TTRP_EFFECT_H
#define TTRP_EFFECT_H

#include "core.h"
#include "paint.h"

#include <stddef.h>

namespace ttrp {

class Mask;
class Picture;
struct Colors;

/* A parameter's kind. */
enum FxParamKind {
    FXP_INT,            /* a whole number, min to max */
    FXP_NUMBER,         /* two decimals, min to max */
    FXP_TOGGLE,         /* 0 or 1 */
    FXP_CHOICE,         /* 0 to the number of choices less one */
    FXP_COLOUR          /* FXC_* */
};

/* A colour parameter's values. */
enum FxColourChoice {
    FXC_FG,
    FXC_BG,
    FXC_CLEAR
};

struct FxParam {
    int kind;
    const char* name;       /* external effects: $NAME in the command */
    const char* label;
    double min, max, def;
    const char* choices;    /* FXP_CHOICE: "Outside|Inside" */
};

/* How many choices a "A|B|C" list has, and the i-th into buf. */
int fx_nchoices(const char* choices);
void fx_choice(const char* choices, int i, char* buf, size_t len);

const int k_fx_params = 8;

struct FxValues {
    double v[k_fx_params];
    FxValues();
    int i(int k) const;     /* rounded */
};

/* Pixels of one mode: indexed (index, cover: bpp 2) or RGBA (bpp 4). */
class FxImage {
public:
    FxImage();
    ~FxImage();
    bool alloc(int w, int h, int bpp);  /* all clear; false if out of memory */
    void free();
    void take(FxImage& o);
    unsigned char* at(int x, int y) const { return px + ((size_t)y * w + x) * bpp; }
    /* Pixel x, y with x and y clamped to the image: the edge repeated. */
    const unsigned char* clamped(int x, int y) const;
    /* Is pixel x, y opaque enough to count (alpha 128 or more)? Out of
     * the image: no. */
    bool solid(int x, int y) const;

    int w, h, bpp;
    unsigned char* px;

private:
    FxImage(const FxImage&);
    FxImage& operator=(const FxImage&);
};

/* Where the output of an effect that changes the size goes. */
enum FxAnchor {
    FXA_TOP_LEFT,       /* at the region's top left (Scale2x) */
    FXA_CENTRE          /* centred on the region (rotation) */
};

/* Told how far a long effect is, and asked whether to go on: the
 * window shows a bar and a Stop button. */
class FxProgress {
public:
    virtual ~FxProgress() {}
    /* done: 0 to 1; false: stop. */
    virtual bool step(double done) = 0;
};

/* What an effect gets besides the pixels. */
struct FxEnv {
    FxValues values;
    FxProgress* progress;   /* 0: none */
    double p0, p1;          /* the part of the bar this effect fills */
    mutable bool stopped;   /* progress said stop */
    /* Row i of n done: false (and stopped) if the effect is to stop. */
    bool tick(int i, int n) const;
    const Colors* colors;   /* the picture's palette (an RGB picture's swatches) */
    Mode pic_mode;
    Colour fg, bg;
    Rect region;            /* the pixels the output keeps, in the input's coordinates */
    int x0, y0;             /* the input's top left in the picture */
    FxEnv();
    /* Colour parameter k as a pixel of bpp bytes. */
    void colour(int k, int bpp, unsigned char* px) const;
    /* An indexed or RGBA pixel's RGBA. */
    void rgba(const unsigned char* px, int bpp, unsigned char* out) const;
};

class Effect {
public:
    virtual ~Effect() {}
    /* The menu's label, without "...". */
    virtual const char* name() const = 0;
    virtual int nparams() const { return 0; }
    virtual const FxParam* param(int k) const
    {
        (void)k;
        return 0;
    }
    /* Works on indexed pixels as they are (else RGBA). */
    virtual bool indexed() const { return false; }
    /* Only in RGB pictures (dither to the palette). */
    virtual bool rgb_only() const { return false; }
    /* How far past the region it reads. */
    virtual int margin(const FxValues& v) const
    {
        (void)v;
        return 0;
    }
    /* Its output can be another size than its input (then the input has
     * no margin and its pixels outside the selection are clear). */
    virtual bool resizes() const { return false; }
    virtual int anchor() const { return FXA_TOP_LEFT; }
    /* Its output from in (into out, which it allocates, bpp in.bpp);
     * false if out of memory. */
    virtual bool apply(const FxEnv& env, const FxImage& in, FxImage* out) const = 0;
    /* An external effect: apply() is not used (extfx.h). */
    virtual bool external() const { return false; }
};

/* The built-in effects' base: a name and a table of parameters. */
class FxBase : public Effect {
public:
    FxBase(const char* name, const FxParam* params, int n) : name_(name), p_(params), n_(n) {}
    const char* name() const { return name_; }
    int nparams() const { return n_; }
    const FxParam* param(int k) const { return k >= 0 && k < n_ ? &p_[k] : 0; }

protected:
    /* out as a copy of in: what most effects start from. */
    static bool copy_in(const FxImage& in, FxImage* out);

private:
    const char* name_;
    const FxParam* p_;
    int n_;
};

/* The built-in effects, in the menu's order; a 0 between groups. */
int fx_builtin_count();
const Effect* fx_builtin(int i);
/* By name (scripts and the tests); 0 if none. */
const Effect* fx_find(const char* name);
/* Each parameter's default. */
void fx_defaults(const Effect& e, FxValues* v);

/* One run of an effect on a picture's current layer. */
class FxRun {
public:
    FxRun();
    /* The input: the selection's bounds (sel, 0 for none), else clip (the
     * sprite view's cell; empty: the layer), with margin around it inside
     * the layer, in RGBA or the picture's pixels (rgba false). lift: the
     * pixels outside the selection come clear (effects that resize).
     * False, with why, if there is nothing to do it on. */
    bool begin(const Picture& p, const Mask* sel, const Rect& clip, int margin, bool rgba,
               bool lift, char* err, size_t errlen);

    FxImage in;
    Rect in_rect;           /* in's place in the picture */
    Rect region;            /* the pixels changed, in the picture */
    Rect bound;             /* where output may go: the clip, or the layer */

    /* The environment for an effect: in's coordinates. */
    void env(const Picture& p, const PaintState& st, const FxValues& v, FxEnv* e) const;
    /* Asked along the way in commit's mapping to the palette (0: none);
     * stopped: it said stop, and nothing was changed. */
    FxProgress* progress;
    bool stopped;
    /* out to the current layer as one undo step named step. Output of
     * in's size replaces the region; any other size (resized) takes
     * the region's selected pixels away and goes over what is left, at
     * anchor. RGBA output in an indexed picture is mapped to the palette
     * with dither (ti::Dither). *dirty: the area changed. False, with
     * why, if the layer is locked or memory ran out. */
    bool commit(Picture& p, const FxImage& out, bool resized, int anchor, int dither,
                const char* step, Rect* dirty, char* err, size_t errlen);

private:
    FxRun(const FxRun&);
    FxRun& operator=(const FxRun&);

    const Mask* sel_;
    bool rgba_;
};

/* An effect run at once (built-in ones): begin, apply, commit. With
 * progress, it may be stopped: false, err "Stopped", nothing changed. */
bool fx_apply(Picture& p, const Effect& e, const FxValues& v, const PaintState& st,
              const Mask* sel, int dither, Rect* dirty, char* err, size_t errlen,
              FxProgress* progress = 0);

/* For the effects' files: the colour helpers. */
void rgb_to_hsl(int r, int g, int b, double* h, double* s, double* l);
void hsl_to_rgb(double h, double s, double l, int* r, int* g, int* b);
int clamp255(int v);
int luma(const unsigned char* rgba);

} /* namespace ttrp */

#endif
