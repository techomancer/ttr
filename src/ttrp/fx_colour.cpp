/*
 * The colour effects (DESIGN.md section 10): invert, hue, saturation and
 * lightness, brightness and contrast, posterize, threshold, desaturate,
 * replace colour, dither to the palette. Each pixel by itself.
 */
#include "effect.h"
#include "picture.h"

#include "../../ti/ti.h"

#include <math.h>
#include <string.h>

namespace ttrp {

namespace {

/* RGBA effects that change each pixel's colour and keep its alpha:
 * map() changes c[0..2]. */
class PerPixel : public FxBase {
public:
    PerPixel(const char* n, const FxParam* p, int np) : FxBase(n, p, np) {}
    bool apply(const FxEnv& env, const FxImage& in, FxImage* out) const
    {
        if (!copy_in(in, out))
            return false;
        prepare(env);
        unsigned char* c = out->px;
        for (int y = 0; y < in.h; y++) {
            if (!env.tick(y, in.h))
                return false;
            for (int x = 0; x < in.w; x++, c += 4)
                if (c[3])
                    map(c);
        }
        return true;
    }

protected:
    virtual void prepare(const FxEnv& env) const { (void)env; }
    virtual void map(unsigned char* c) const = 0;
};

/* ---- invert ---- */

class Invert : public PerPixel {
public:
    Invert() : PerPixel("Invert", 0, 0) {}
    void map(unsigned char* c) const
    {
        c[0] = (unsigned char)(255 - c[0]);
        c[1] = (unsigned char)(255 - c[1]);
        c[2] = (unsigned char)(255 - c[2]);
    }
};

/* ---- hue, saturation, lightness ---- */

const FxParam k_hsl[] = {
    { FXP_INT, "HUE", "Hue", -180, 180, 0, 0 },
    { FXP_INT, "SATURATION", "Saturation", -100, 100, 0, 0 },
    { FXP_INT, "LIGHTNESS", "Lightness", -100, 100, 0, 0 }
};

class Hsl : public PerPixel {
public:
    Hsl() : PerPixel("Hue, Saturation, Lightness", k_hsl, 3), hue_(0), sat_(0), light_(0) {}
    void prepare(const FxEnv& env) const
    {
        hue_ = env.values.v[0];
        sat_ = env.values.v[1] / 100;
        light_ = env.values.v[2] / 100;
    }
    void map(unsigned char* c) const
    {
        double h, s, l;
        rgb_to_hsl(c[0], c[1], c[2], &h, &s, &l);
        h += hue_;
        s = sat_ >= 0 ? s + (1 - s) * sat_ * (s > 0 ? 1 : 0) : s * (1 + sat_);
        l = light_ >= 0 ? l + (1 - l) * light_ : l * (1 + light_);
        int r, g, b;
        hsl_to_rgb(h, s, l, &r, &g, &b);
        c[0] = (unsigned char)r;
        c[1] = (unsigned char)g;
        c[2] = (unsigned char)b;
    }

private:
    mutable double hue_, sat_, light_;
};

/* ---- brightness, contrast ---- */

const FxParam k_bc[] = {
    { FXP_INT, "BRIGHTNESS", "Brightness", -100, 100, 0, 0 },
    { FXP_INT, "CONTRAST", "Contrast", -100, 100, 0, 0 }
};

class BrightContrast : public PerPixel {
public:
    BrightContrast() : PerPixel("Brightness, Contrast", k_bc, 2) {}
    void prepare(const FxEnv& env) const
    {
        double b = env.values.v[0] * 255 / 100;
        double k = env.values.v[1];
        double f = k >= 0 ? 100 / (101 - k) : (100 + k) / 100;
        for (int i = 0; i < 256; i++)
            lut_[i] = (unsigned char)clamp255((int)floor((i - 127.5) * f + 127.5 + b + 0.5));
    }
    void map(unsigned char* c) const
    {
        c[0] = lut_[c[0]];
        c[1] = lut_[c[1]];
        c[2] = lut_[c[2]];
    }

private:
    mutable unsigned char lut_[256];
};

/* ---- posterize ---- */

const FxParam k_post[] = { { FXP_INT, "LEVELS", "Levels", 2, 32, 4, 0 } };

class Posterize : public PerPixel {
public:
    Posterize() : PerPixel("Posterize", k_post, 1) {}
    void prepare(const FxEnv& env) const
    {
        int n = env.values.i(0);
        if (n < 2)
            n = 2;
        for (int i = 0; i < 256; i++) {
            int q = (i * (n - 1) + 127) / 255;
            lut_[i] = (unsigned char)((q * 255 + (n - 1) / 2) / (n - 1));
        }
    }
    void map(unsigned char* c) const
    {
        c[0] = lut_[c[0]];
        c[1] = lut_[c[1]];
        c[2] = lut_[c[2]];
    }

private:
    mutable unsigned char lut_[256];
};

/* ---- desaturate ---- */

class Desaturate : public PerPixel {
public:
    Desaturate() : PerPixel("Desaturate", 0, 0) {}
    void map(unsigned char* c) const { c[0] = c[1] = c[2] = (unsigned char)luma(c); }
};

/* ---- threshold: indexed as it is ---- */

const FxParam k_thr[] = {
    { FXP_INT, "LEVEL", "Level", 0, 255, 128, 0 },
    { FXP_COLOUR, "DARK", "Dark pixels", 0, 2, FXC_FG, 0 },
    { FXP_COLOUR, "LIGHT", "Light pixels", 0, 2, FXC_BG, 0 }
};

class Threshold : public FxBase {
public:
    Threshold() : FxBase("Threshold", k_thr, 3) {}
    bool indexed() const { return true; }
    bool apply(const FxEnv& env, const FxImage& in, FxImage* out) const
    {
        if (!copy_in(in, out))
            return false;
        int level = env.values.i(0);
        unsigned char dark[4], light[4], c[4];
        env.colour(1, in.bpp, dark);
        env.colour(2, in.bpp, light);
        for (int y = 0; y < in.h && env.tick(y, in.h); y++)
            for (int x = 0; x < in.w; x++) {
                unsigned char* p = out->at(x, y);
                if (!p[in.bpp - 1])
                    continue;
                env.rgba(p, in.bpp, c);
                if (!c[3])
                    continue;
                memcpy(p, luma(c) >= level ? light : dark, (size_t)in.bpp);
            }
        return !env.stopped;
    }
};

/* ---- replace colour: indexed as it is ---- */

const FxParam k_repl[] = {
    { FXP_COLOUR, "FROM", "Replace", 0, 2, FXC_FG, 0 },
    { FXP_COLOUR, "TO", "With", 0, 2, FXC_BG, 0 },
    { FXP_INT, "TOLERANCE", "Tolerance (RGB)", 0, 255, 0, 0 }
};

class ReplaceColour : public FxBase {
public:
    ReplaceColour() : FxBase("Replace Colour", k_repl, 3) {}
    bool indexed() const { return true; }
    bool apply(const FxEnv& env, const FxImage& in, FxImage* out) const
    {
        if (!copy_in(in, out))
            return false;
        unsigned char from[4], to[4];
        int bpp = in.bpp;
        env.colour(0, bpp, from);
        env.colour(1, bpp, to);
        int tol = bpp == 4 ? env.values.i(2) : 0;
        bool from_clear = !from[bpp - 1];
        for (int y = 0; y < in.h && env.tick(y, in.h); y++)
            for (int x = 0; x < in.w; x++) {
                unsigned char* p = out->at(x, y);
                bool clear = !p[bpp - 1];
                bool hit;
                if (from_clear || clear)
                    hit = from_clear && clear;
                else if (bpp == 2)
                    hit = p[0] == from[0];
                else {
                    hit = true;
                    for (int c = 0; c < 3 && hit; c++) {
                        int d = p[c] - from[c];
                        hit = (d < 0 ? -d : d) <= tol;
                    }
                }
                if (!hit)
                    continue;
                if (bpp == 4 && to[3] && !clear) {
                    /* RGB keeps the pixel's alpha. */
                    unsigned char a = p[3];
                    memcpy(p, to, 4);
                    p[3] = a;
                } else {
                    memcpy(p, to, (size_t)bpp);
                }
            }
        return !env.stopped;
    }
};

/* ---- dither to the palette (RGB pictures) ---- */

const FxParam k_dith[] = {
    { FXP_CHOICE, "DITHER", "Dither", 0, 2, 2, "None|Ordered|Floyd-Steinberg" },
    { FXP_CHOICE, "COLOURS", "Colours", 0, 1, 0, "The palette|FG's range" }
};

class DitherToPalette : public FxBase {
public:
    DitherToPalette() : FxBase("Dither to Palette", k_dith, 2) {}
    bool rgb_only() const { return true; }
    bool apply(const FxEnv& env, const FxImage& in, FxImage* out) const
    {
        if (!copy_in(in, out))
            return false;
        ti::Palette pal;
        const Colors& cs = *env.colors;
        int lo = 0, hi = cs.pal.n - 1;
        if (env.values.i(1) == 1 && env.fg.index >= 0) {
            int r = cs.range_of(env.fg.index);
            if (r >= 0)
                lo = cs.ranges[r].low, hi = cs.ranges[r].high;
        }
        for (int i = lo; i <= hi && i < cs.pal.n; i++)
            if (cs.pal.c[i][3]) {
                memcpy(pal.c[pal.n], cs.pal.c[i], 3);
                pal.c[pal.n++][3] = 255;
            }
        static const int k_d[3] = { ti::DITHER_NONE, ti::DITHER_ORDERED, ti::DITHER_FS };
        int d = env.values.i(0);
        ti::Remapper rm;
        if (!pal.n || !rm.init(pal, k_d[d < 0 || d > 2 ? 0 : d], in.w))
            return pal.n == 0;
        unsigned char* idx = new unsigned char[(size_t)in.w * 2];
        for (int y = 0; y < in.h; y++) {
            if (!env.tick(y, in.h)) {
                delete[] idx;
                return false;
            }
            rm.row(in.at(0, y), y, idx, idx + in.w);
            for (int x = 0; x < in.w; x++) {
                unsigned char* p = out->at(x, y);
                if (!idx[in.w + x]) {
                    memset(p, 0, 4);
                    continue;
                }
                memcpy(p, pal.c[idx[x]], 3);
                p[3] = 255;
            }
        }
        delete[] idx;
        return true;
    }
};

const Invert k_invert;
const Hsl k_hsl_fx;
const BrightContrast k_bc_fx;
const Posterize k_post_fx;
const Threshold k_thr_fx;
const Desaturate k_desat;
const ReplaceColour k_repl_fx;
const DitherToPalette k_dith_fx;

const Effect* const k_all[] = { &k_invert,  &k_hsl_fx, &k_bc_fx,   &k_post_fx,
                                &k_thr_fx,  &k_desat,  &k_repl_fx, &k_dith_fx };

} /* namespace */

const Effect* fx_colour_effect(int i)
{
    return i >= 0 && i < (int)(sizeof(k_all) / sizeof(k_all[0])) ? k_all[i] : 0;
}

} /* namespace ttrp */
