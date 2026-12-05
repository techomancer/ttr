/*
 * The pixel art effects (DESIGN.md section 10): outline, drop shadow,
 * remove lone pixels, Scale2x and Scale3x, RotSprite. They compare
 * pixels and copy them, so indexed pictures keep their indices.
 */
#include "effect.h"

#include <math.h>
#include <string.h>

namespace ttrp {

namespace {

bool same(const unsigned char* a, const unsigned char* b, int bpp)
{
    /* Clear pixels are all alike, whatever their colour bytes. */
    if (!a[bpp - 1] || !b[bpp - 1])
        return !a[bpp - 1] && !b[bpp - 1];
    return memcmp(a, b, (size_t)bpp) == 0;
}

/* ---- outline ---- */

const FxParam k_outline[] = {
    { FXP_CHOICE, "WHERE", "Where", 0, 1, 0, "Outside|Inside" },
    { FXP_TOGGLE, "CORNERS", "Corners", 0, 1, 0, 0 },
    { FXP_COLOUR, "COLOUR", "Colour", 0, 2, FXC_FG, 0 }
};

class Outline : public FxBase {
public:
    Outline() : FxBase("Outline", k_outline, 3) {}
    bool indexed() const { return true; }
    int margin(const FxValues&) const { return 1; }
    bool apply(const FxEnv& env, const FxImage& in, FxImage* out) const
    {
        if (!copy_in(in, out))
            return false;
        bool inside = env.values.i(0) == 1, corners = env.values.i(1) != 0;
        unsigned char col[4];
        env.colour(2, in.bpp, col);
        for (int y = 0; y < in.h && env.tick(y, in.h); y++)
            for (int x = 0; x < in.w; x++) {
                bool s = in.solid(x, y);
                if (s != inside)
                    continue;
                /* Outside: a clear pixel by a solid one; inside: a solid
                 * pixel by a clear one (or the edge of the layer). */
                bool hit = false;
                for (int dy = -1; dy <= 1 && !hit; dy++)
                    for (int dx = -1; dx <= 1 && !hit; dx++) {
                        if ((!dx && !dy) || (!corners && dx && dy))
                            continue;
                        hit = in.solid(x + dx, y + dy) != inside;
                    }
                if (hit)
                    memcpy(out->at(x, y), col, (size_t)in.bpp);
            }
        return !env.stopped;
    }
};

/* ---- drop shadow ---- */

const FxParam k_shadow[] = {
    { FXP_INT, "X", "Across", -16, 16, 1, 0 },
    { FXP_INT, "Y", "Down", -16, 16, 1, 0 },
    { FXP_COLOUR, "COLOUR", "Colour", 0, 2, FXC_FG, 0 },
    { FXP_INT, "OPACITY", "Opacity (RGB)", 1, 255, 255, 0 }
};

class DropShadow : public FxBase {
public:
    DropShadow() : FxBase("Drop Shadow", k_shadow, 4) {}
    bool indexed() const { return true; }
    int margin(const FxValues& v) const
    {
        int a = v.i(0) < 0 ? -v.i(0) : v.i(0), b = v.i(1) < 0 ? -v.i(1) : v.i(1);
        return a > b ? a : b;
    }
    bool apply(const FxEnv& env, const FxImage& in, FxImage* out) const
    {
        if (!copy_in(in, out))
            return false;
        int dx = env.values.i(0), dy = env.values.i(1);
        unsigned char col[4];
        env.colour(2, in.bpp, col);
        if (in.bpp == 4 && col[3])
            col[3] = (unsigned char)(col[3] * env.values.i(3) / 255);
        for (int y = 0; y < in.h && env.tick(y, in.h); y++)
            for (int x = 0; x < in.w; x++) {
                unsigned char* p = out->at(x, y);
                if (p[in.bpp - 1] || !in.solid(x - dx, y - dy))
                    continue;
                memcpy(p, col, (size_t)in.bpp);
            }
        return !env.stopped;
    }
};

/* ---- remove lone pixels ---- */

const FxParam k_lone[] = { { FXP_CHOICE, "TOUCH", "Lone if no match", 0, 1, 0,
                             "In 8 neighbours|In 4 neighbours" } };

class RemoveLone : public FxBase {
public:
    RemoveLone() : FxBase("Remove Lone Pixels", k_lone, 1) {}
    bool indexed() const { return true; }
    int margin(const FxValues&) const { return 1; }
    bool apply(const FxEnv& env, const FxImage& in, FxImage* out) const
    {
        if (!copy_in(in, out))
            return false;
        bool four = env.values.i(0) == 1;
        int bpp = in.bpp;
        for (int y = 0; y < in.h && env.tick(y, in.h); y++)
            for (int x = 0; x < in.w; x++) {
                const unsigned char* p = in.at(x, y);
                const unsigned char* nb[8];
                int n = 0;
                bool alone = true;
                for (int dy = -1; dy <= 1; dy++)
                    for (int dx = -1; dx <= 1; dx++) {
                        if (!dx && !dy)
                            continue;
                        int nx = x + dx, ny = y + dy;
                        if (nx < 0 || ny < 0 || nx >= in.w || ny >= in.h)
                            continue;
                        const unsigned char* q = in.at(nx, ny);
                        nb[n++] = q;
                        if ((!four || !dx || !dy) && same(p, q, bpp))
                            alone = false;
                    }
                if (!alone || n < 3)
                    continue;
                /* The neighbours' commonest pixel takes its place. */
                int best = 0, best_n = 0;
                for (int i = 0; i < n; i++) {
                    int c = 0;
                    for (int j = 0; j < n; j++)
                        if (same(nb[i], nb[j], bpp))
                            c++;
                    if (c > best_n)
                        best = i, best_n = c;
                }
                memcpy(out->at(x, y), nb[best], (size_t)bpp);
            }
        return !env.stopped;
    }
};

/* ---- Scale2x, Scale3x (AdvMAME's) ---- */

/* The pixels around the image, for Scale2x: clear when its edge has
 * clear pixels (a sprite: there is nothing around it), else the edge
 * repeated (an opaque picture goes on). */
class Around {
public:
    explicit Around(const FxImage& in) : in_(in), clear_(false)
    {
        memset(none_, 0, sizeof(none_));
        int a = in.bpp - 1;
        for (int x = 0; x < in.w && !clear_; x++)
            clear_ = !in.at(x, 0)[a] || !in.at(x, in.h - 1)[a];
        for (int y = 0; y < in.h && !clear_; y++)
            clear_ = !in.at(0, y)[a] || !in.at(in.w - 1, y)[a];
    }
    const unsigned char* operator()(int x, int y) const
    {
        if (clear_ && (x < 0 || y < 0 || x >= in_.w || y >= in_.h))
            return none_;
        return in_.clamped(x, y);
    }

private:
    const FxImage& in_;
    bool clear_;
    unsigned char none_[4];
};

/* in scaled by 2 into out (allocated); env's bar from f0 to f1. False
 * if out of memory or stopped. */
bool scale2x(const FxImage& in, FxImage* out, const FxEnv& env, double f0, double f1)
{
    if (!out->alloc(in.w * 2, in.h * 2, in.bpp))
        return false;
    int bpp = in.bpp;
    Around nb(in);
    FxEnv part = env;
    for (int y = 0; y < in.h; y++) {
        part.p0 = env.p0 + (env.p1 - env.p0) * f0;
        part.p1 = env.p0 + (env.p1 - env.p0) * f1;
        if (!part.tick(y, in.h)) {
            env.stopped = true;
            return false;
        }
        for (int x = 0; x < in.w; x++) {
            const unsigned char* b = nb(x, y - 1);
            const unsigned char* d = nb(x - 1, y);
            const unsigned char* e = in.at(x, y);
            const unsigned char* f = nb(x + 1, y);
            const unsigned char* h = nb(x, y + 1);
            const unsigned char *e0 = e, *e1 = e, *e2 = e, *e3 = e;
            if (!same(b, h, bpp) && !same(d, f, bpp)) {
                if (same(d, b, bpp))
                    e0 = d;
                if (same(b, f, bpp))
                    e1 = f;
                if (same(d, h, bpp))
                    e2 = d;
                if (same(h, f, bpp))
                    e3 = f;
            }
            memcpy(out->at(2 * x, 2 * y), e0, (size_t)bpp);
            memcpy(out->at(2 * x + 1, 2 * y), e1, (size_t)bpp);
            memcpy(out->at(2 * x, 2 * y + 1), e2, (size_t)bpp);
            memcpy(out->at(2 * x + 1, 2 * y + 1), e3, (size_t)bpp);
        }
    }
    return true;
}

bool scale3x(const FxImage& in, FxImage* out, const FxEnv& env, double f0, double f1)
{
    if (!out->alloc(in.w * 3, in.h * 3, in.bpp))
        return false;
    int bpp = in.bpp;
    Around nb(in);
    FxEnv part = env;
    for (int y = 0; y < in.h; y++) {
        part.p0 = env.p0 + (env.p1 - env.p0) * f0;
        part.p1 = env.p0 + (env.p1 - env.p0) * f1;
        if (!part.tick(y, in.h)) {
            env.stopped = true;
            return false;
        }
        for (int x = 0; x < in.w; x++) {
            const unsigned char* a = nb(x - 1, y - 1);
            const unsigned char* b = nb(x, y - 1);
            const unsigned char* c = nb(x + 1, y - 1);
            const unsigned char* d = nb(x - 1, y);
            const unsigned char* e = in.at(x, y);
            const unsigned char* f = nb(x + 1, y);
            const unsigned char* g = nb(x - 1, y + 1);
            const unsigned char* h = nb(x, y + 1);
            const unsigned char* i = nb(x + 1, y + 1);
            const unsigned char* o[9] = { e, e, e, e, e, e, e, e, e };
            if (!same(b, h, bpp) && !same(d, f, bpp)) {
                bool db = same(d, b, bpp), bf = same(b, f, bpp);
                bool dh = same(d, h, bpp), hf = same(h, f, bpp);
                if (db)
                    o[0] = d;
                if ((db && !same(e, c, bpp)) || (bf && !same(e, a, bpp)))
                    o[1] = b;
                if (bf)
                    o[2] = f;
                if ((db && !same(e, g, bpp)) || (dh && !same(e, a, bpp)))
                    o[3] = d;
                if ((bf && !same(e, i, bpp)) || (hf && !same(e, c, bpp)))
                    o[5] = f;
                if (dh)
                    o[6] = d;
                if ((dh && !same(e, i, bpp)) || (hf && !same(e, g, bpp)))
                    o[7] = h;
                if (hf)
                    o[8] = f;
            }
            for (int k = 0; k < 9; k++)
                memcpy(out->at(3 * x + k % 3, 3 * y + k / 3), o[k], (size_t)bpp);
        }
    }
    return true;
}

class Scale2x : public FxBase {
public:
    Scale2x() : FxBase("Scale2x", 0, 0) {}
    bool indexed() const { return true; }
    bool resizes() const { return true; }
    bool apply(const FxEnv& env, const FxImage& in, FxImage* out) const
    {
        return scale2x(in, out, env, 0, 1);
    }
};

class Scale3x : public FxBase {
public:
    Scale3x() : FxBase("Scale3x", 0, 0) {}
    bool indexed() const { return true; }
    bool resizes() const { return true; }
    bool apply(const FxEnv& env, const FxImage& in, FxImage* out) const
    {
        return scale3x(in, out, env, 0, 1);
    }
};

/* ---- RotSprite: Scale2x three times, turned, and sampled back ---- */

const FxParam k_rot[] = { { FXP_INT, "ANGLE", "Angle (clockwise)", -180, 180, 15, 0 } };

class RotSprite : public FxBase {
public:
    RotSprite() : FxBase("RotSprite", k_rot, 1) {}
    bool indexed() const { return true; }
    bool resizes() const { return true; }
    int anchor() const { return FXA_CENTRE; }
    bool apply(const FxEnv& env, const FxImage& in, FxImage* out) const
    {
        double a = env.values.v[0] * 3.14159265358979 / 180;
        /* Up to 8 times (fewer for large areas: 16M pixels at most). */
        FxImage big, tmp;
        int k = 1;
        if (!copy_in(in, &big))
            return false;
        for (int pass = 0; pass < 3; pass++) {
            if ((double)big.w * big.h * 4 > 16777216.0)
                break;
            /* Each pass four times the last: a 21st, 4/21, 16/21 of the
             * first 70% of the bar. */
            static const double k_at[4] = { 0, 0.7 / 21, 0.7 * 5 / 21, 0.7 };
            if (!scale2x(big, &tmp, env, k_at[pass], k_at[pass + 1]))
                return false;
            big.take(tmp);
            k *= 2;
        }
        double ca = cos(a), sa = sin(a);
        double hw = in.w / 2.0, hh = in.h / 2.0;
        /* The turned rectangle's bounds. */
        double ex = fabs(hw * ca) + fabs(hh * sa), ey = fabs(hw * sa) + fabs(hh * ca);
        int ow = (int)ceil(ex * 2 - 1e-6), oh = (int)ceil(ey * 2 - 1e-6);
        if ((ow - in.w) & 1)
            ow++;
        if ((oh - in.h) & 1)
            oh++;
        if (!out->alloc(ow, oh, in.bpp))
            return false;
        FxEnv part = env;
        part.p0 = env.p0 + (env.p1 - env.p0) * 0.7;
        for (int y = 0; y < oh; y++) {
            if (!part.tick(y, oh)) {
                env.stopped = true;
                return false;
            }
            for (int x = 0; x < ow; x++) {
                /* The output pixel's centre turned back into the input. */
                double px = x + 0.5 - ow / 2.0, py = y + 0.5 - oh / 2.0;
                double sx = px * ca + py * sa + hw, sy = -px * sa + py * ca + hh;
                int bx = (int)floor(sx * k), by = (int)floor(sy * k);
                if (bx < 0 || by < 0 || bx >= big.w || by >= big.h)
                    continue;
                memcpy(out->at(x, y), big.at(bx, by), (size_t)in.bpp);
            }
        }
        return true;
    }
};

const Outline k_outline_fx;
const DropShadow k_shadow_fx;
const RemoveLone k_lone_fx;
const Scale2x k_s2;
const Scale3x k_s3;
const RotSprite k_rot_fx;

const Effect* const k_all[] = { &k_outline_fx, &k_shadow_fx, &k_lone_fx,
                                &k_s2,         &k_s3,        &k_rot_fx };

} /* namespace */

const Effect* fx_pixel_effect(int i)
{
    return i >= 0 && i < (int)(sizeof(k_all) / sizeof(k_all[0])) ? k_all[i] : 0;
}

} /* namespace ttrp */
