/* Effects: the parameters, the run on a layer (effect.h). */
#include "effect.h"
#include "layer.h"
#include "mask.h"
#include "picture.h"

#include "../../ti/ti.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

namespace ttrp {

/* The effects' files (fx_colour.cpp, fx_pixel.cpp): effect i of each,
 * 0 past the last. */
const Effect* fx_colour_effect(int i);
const Effect* fx_pixel_effect(int i);
const Effect* fx_filter_effect(int i);

namespace {

int fdiv(int a, int b)
{
    return a >= 0 ? a / b : -((-a + b - 1) / b);
}

typedef const Effect* (*FxList)(int);
const FxList k_lists[] = { fx_colour_effect, fx_pixel_effect, fx_filter_effect };
const int k_nlists = (int)(sizeof(k_lists) / sizeof(k_lists[0]));

/* The built-ins with the separators: built once. */
const Effect* g_fx[64];
int g_nfx = -1;

void list_fx()
{
    if (g_nfx >= 0)
        return;
    g_nfx = 0;
    for (int l = 0; l < k_nlists; l++) {
        if (l > 0)
            g_fx[g_nfx++] = 0;
        for (int i = 0; k_lists[l](i) && g_nfx < 64; i++)
            g_fx[g_nfx++] = k_lists[l](i);
    }
}

} /* namespace */

/* ---- parameters ------------------------------------------------------------- */

int fx_nchoices(const char* choices)
{
    if (!choices || !*choices)
        return 0;
    int n = 1;
    for (const char* s = choices; *s; s++)
        if (*s == '|')
            n++;
    return n;
}

void fx_choice(const char* choices, int i, char* buf, size_t len)
{
    buf[0] = 0;
    if (!choices || len == 0)
        return;
    const char* s = choices;
    for (; i > 0 && *s; s++)
        if (*s == '|')
            i--;
    size_t n = 0;
    while (s[n] && s[n] != '|')
        n++;
    if (n >= len)
        n = len - 1;
    memcpy(buf, s, n);
    buf[n] = 0;
}

FxValues::FxValues()
{
    for (int k = 0; k < k_fx_params; k++)
        v[k] = 0;
}

int FxValues::i(int k) const
{
    return (int)floor(v[k] + 0.5);
}

void fx_defaults(const Effect& e, FxValues* v)
{
    *v = FxValues();
    for (int k = 0; k < e.nparams() && k < k_fx_params; k++)
        v->v[k] = e.param(k)->def;
}

int fx_builtin_count()
{
    list_fx();
    return g_nfx;
}

const Effect* fx_builtin(int i)
{
    list_fx();
    return i >= 0 && i < g_nfx ? g_fx[i] : 0;
}

const Effect* fx_find(const char* name)
{
    list_fx();
    for (int i = 0; i < g_nfx; i++) {
        if (!g_fx[i])
            continue;
        /* Without spaces, case or punctuation: "huesaturationlightness". */
        const char* a = g_fx[i]->name();
        const char* b = name;
        for (;;) {
            while (*a && !((*a >= 'a' && *a <= 'z') || (*a >= 'A' && *a <= 'Z') ||
                           (*a >= '0' && *a <= '9')))
                a++;
            while (*b && !((*b >= 'a' && *b <= 'z') || (*b >= 'A' && *b <= 'Z') ||
                           (*b >= '0' && *b <= '9')))
                b++;
            int ca = *a >= 'A' && *a <= 'Z' ? *a - 'A' + 'a' : *a;
            int cb = *b >= 'A' && *b <= 'Z' ? *b - 'A' + 'a' : *b;
            if (ca != cb)
                break;
            if (!ca)
                return g_fx[i];
            a++;
            b++;
        }
    }
    return 0;
}

/* ---- images ----------------------------------------------------------------- */

FxImage::FxImage() : w(0), h(0), bpp(4), px(0)
{
}

FxImage::~FxImage()
{
    ::free(px);
}

bool FxImage::alloc(int aw, int ah, int abpp)
{
    free();
    if (aw <= 0 || ah <= 0 || (double)aw * ah > (double)ti::k_max_pixels * 2)
        return false;
    px = (unsigned char*)calloc((size_t)aw * ah, (size_t)abpp);
    if (!px)
        return false;
    w = aw;
    h = ah;
    bpp = abpp;
    return true;
}

void FxImage::free()
{
    ::free(px);
    px = 0;
    w = h = 0;
}

void FxImage::take(FxImage& o)
{
    free();
    px = o.px;
    w = o.w;
    h = o.h;
    bpp = o.bpp;
    o.px = 0;
    o.w = o.h = 0;
}

const unsigned char* FxImage::clamped(int x, int y) const
{
    if (x < 0)
        x = 0;
    else if (x >= w)
        x = w - 1;
    if (y < 0)
        y = 0;
    else if (y >= h)
        y = h - 1;
    return at(x, y);
}

bool FxImage::solid(int x, int y) const
{
    return x >= 0 && y >= 0 && x < w && y < h && at(x, y)[bpp - 1] >= 128;
}

bool FxBase::copy_in(const FxImage& in, FxImage* out)
{
    if (!out->alloc(in.w, in.h, in.bpp))
        return false;
    memcpy(out->px, in.px, (size_t)in.w * in.h * in.bpp);
    return true;
}

/* ---- the environment ---------------------------------------------------------- */

FxEnv::FxEnv()
    : progress(0), p0(0), p1(1), stopped(false), colors(0), pic_mode(MODE_RGB), x0(0), y0(0)
{
}

bool FxEnv::tick(int i, int n) const
{
    if (stopped)
        return false;
    if (!progress)
        return true;
    if (!progress->step(p0 + (p1 - p0) * (n > 0 ? (double)i / n : 1)))
        stopped = true;
    return !stopped;
}

void FxEnv::colour(int k, int bpp, unsigned char* px) const
{
    int c = values.i(k);
    memset(px, 0, (size_t)bpp);
    if (c == FXC_CLEAR)
        return;
    const Colour& col = c == FXC_BG ? bg : fg;
    if (col.clear)
        return;
    if (bpp == 2) {
        if (colors && col.index >= 0 && col.index < colors->pal.n &&
            colors->pal.c[col.index][3] == 0)
            return;
        px[0] = (unsigned char)col.index;
        px[1] = 255;
        return;
    }
    if (pic_mode == MODE_INDEXED && colors && col.index >= 0 && col.index < colors->pal.n)
        memcpy(px, colors->pal.c[col.index], 4);
    else
        memcpy(px, col.rgba, 4);
}

void FxEnv::rgba(const unsigned char* px, int bpp, unsigned char* out) const
{
    if (bpp == 4) {
        memcpy(out, px, 4);
        return;
    }
    if (!px[1] || !colors || px[0] >= colors->pal.n) {
        memset(out, 0, 4);
        return;
    }
    memcpy(out, colors->pal.c[px[0]], 4);
}

/* ---- the run ------------------------------------------------------------------ */

FxRun::FxRun() : progress(0), stopped(false), sel_(0), rgba_(false)
{
}

bool FxRun::begin(const Picture& p, const Mask* sel, const Rect& clip, int margin, bool rgba,
                  bool lift, char* err, size_t errlen)
{
    sel_ = sel;
    rgba_ = rgba;
    bound = p.bounds();
    if (!clip.empty())
        bound.clip(clip);
    if (sel && sel->empty()) {
        snprintf(err, errlen, "The selection is empty");
        return false;
    }
    region = sel ? sel->bounds() : bound;
    region.clip(bound);
    if (region.empty()) {
        snprintf(err, errlen, "Nothing is selected in the cell");
        return false;
    }
    in_rect = Rect(region.x - margin, region.y - margin, region.w + 2 * margin,
                   region.h + 2 * margin);
    in_rect.clip(bound);
    int bpp = rgba ? 4 : p.bpp();
    if (!in.alloc(in_rect.w, in_rect.h, bpp)) {
        snprintf(err, errlen, "Out of memory");
        return false;
    }
    const Layer* l = p.cur();
    const ti::Palette& pal = p.colors.pal;
    for (int y = 0; y < in_rect.h; y++) {
        int py = in_rect.y + y;
        for (int x = 0; x < in_rect.w;) {
            int n = 0;
            const unsigned char* s = l->span(in_rect.x + x, py, in_rect.w - x, &n);
            if (n <= 0)
                n = 1;
            if (s) {
                unsigned char* d = in.at(x, y);
                if (bpp == p.bpp()) {
                    memcpy(d, s, (size_t)n * bpp);
                } else {
                    for (int i = 0; i < n; i++, s += 2, d += 4)
                        if (s[1] && s[0] < pal.n)
                            memcpy(d, pal.c[s[0]], 4);
                }
            }
            x += n;
        }
        if (!lift || !sel)
            continue;
        for (int x = 0; x < in_rect.w; x++) {
            int m = sel->at(in_rect.x + x, py);
            if (m == 255)
                continue;
            unsigned char* d = in.at(x, y);
            if (bpp == 4)
                d[3] = (unsigned char)(d[3] * m / 255);
            else if (m < 128)
                d[0] = d[1] = 0;
        }
    }
    return true;
}

void FxRun::env(const Picture& p, const PaintState& st, const FxValues& v, FxEnv* e) const
{
    e->values = v;
    e->colors = &p.colors;
    e->pic_mode = p.mode();
    e->fg = st.fg;
    e->bg = st.bg;
    e->region = Rect(region.x - in_rect.x, region.y - in_rect.y, region.w, region.h);
    e->x0 = in_rect.x;
    e->y0 = in_rect.y;
}

bool FxRun::commit(Picture& p, const FxImage& out, bool resized, int anchor, int dither,
                   const char* step, Rect* dirty, char* err, size_t errlen)
{
    *dirty = Rect();
    Layer* l = p.cur();
    if (l->locked) {
        snprintf(err, errlen, "The layer is locked");
        return false;
    }
    int bpp = p.bpp();
    if (!resized && (out.w != in_rect.w || out.h != in_rect.h))
        resized = true;
    /* in may have been freed (sent to a program): then no pixel counts
     * as unchanged. */
    bool have_in = in.px && in.w == out.w && in.h == out.h && in.bpp == 4;
    /* RGBA in an indexed picture: to the palette, the pixels the effect
     * did not change as they were. */
    FxImage mapped;
    const FxImage* o = &out;
    if (out.bpp != bpp) {
        if (bpp != 2 || out.bpp != 4 || !mapped.alloc(out.w, out.h, 2)) {
            snprintf(err, errlen, "Out of memory");
            return false;
        }
        ti::Remapper rm;
        unsigned char* idx = (unsigned char*)malloc((size_t)out.w * 2);
        if (!idx || !rm.init(p.colors.pal, dither, out.w)) {
            ::free(idx);
            snprintf(err, errlen, "The palette has no colours");
            return false;
        }
        for (int y = 0; y < out.h; y++) {
            if (progress && !progress->step(0.9 + 0.1 * y / out.h)) {
                ::free(idx);
                stopped = true;
                snprintf(err, errlen, "Stopped");
                return false;
            }
            rm.row(out.at(0, y), y, idx, idx + out.w);
            for (int x = 0; x < out.w; x++) {
                unsigned char* d = mapped.at(x, y);
                if (!resized && have_in && memcmp(out.at(x, y), in.at(x, y), 4) == 0) {
                    memcpy(d, l->at(in_rect.x + x, in_rect.y + y), 2);
                    continue;
                }
                d[0] = idx[out.w + x] ? idx[x] : 0;
                d[1] = idx[out.w + x];
            }
        }
        ::free(idx);
        o = &mapped;
    }
    bool locka = l->lock_alpha;
    unsigned char nw[4];
    p.undo.begin(step);
    if (!resized) {
        for (int y = region.y; y < region.y + region.h; y++)
            for (int x = region.x; x < region.x + region.w; x++) {
                int m = sel_ ? sel_->at(x, y) : 255;
                if (!m)
                    continue;
                const unsigned char* s = o->at(x - in_rect.x, y - in_rect.y);
                const unsigned char* old = l->at(x, y);
                if (bpp == 4) {
                    for (int c = 0; c < 4; c++)
                        nw[c] = m == 255 ? s[c]
                                         : (unsigned char)((s[c] * m + old[c] * (255 - m) + 127) /
                                                           255);
                    if (locka)
                        nw[3] = old[3];
                } else {
                    if (m < 128)
                        continue;
                    nw[0] = s[0];
                    nw[1] = s[1];
                    if (locka) {
                        if (!old[1])
                            continue;
                        nw[1] = old[1];
                    }
                    if (!nw[1])
                        nw[0] = 0;
                }
                if (memcmp(nw, old, (size_t)bpp) == 0)
                    continue;
                unsigned char* d = l->put(x, y, &p.undo);
                if (!d)
                    continue;
                memcpy(d, nw, (size_t)bpp);
                dirty->add(x, y);
            }
    } else {
        /* Lifted: the selected pixels go, the output goes over the rest. */
        if (!locka)
            for (int y = region.y; y < region.y + region.h; y++)
                for (int x = region.x; x < region.x + region.w; x++) {
                    int m = sel_ ? sel_->at(x, y) : 255;
                    const unsigned char* old = l->at(x, y);
                    if (!m || !old[bpp - 1])
                        continue;
                    if (bpp == 4) {
                        memcpy(nw, old, 4);
                        nw[3] = (unsigned char)(old[3] * (255 - m) / 255);
                    } else {
                        if (m < 128)
                            continue;
                        nw[0] = nw[1] = 0;
                    }
                    unsigned char* d = l->put(x, y, &p.undo);
                    if (!d)
                        continue;
                    memcpy(d, nw, (size_t)bpp);
                    dirty->add(x, y);
                }
        int ox = region.x, oy = region.y;
        if (anchor == FXA_CENTRE) {
            ox += fdiv(region.w - o->w, 2);
            oy += fdiv(region.h - o->h, 2);
        }
        Rect to(ox, oy, o->w, o->h);
        to.clip(bound);
        for (int y = to.y; y < to.y + to.h; y++)
            for (int x = to.x; x < to.x + to.w; x++) {
                const unsigned char* s = o->at(x - ox, y - oy);
                if (!s[bpp - 1])
                    continue;
                const unsigned char* old = l->at(x, y);
                if (locka && !old[bpp - 1])
                    continue;
                if (bpp == 4) {
                    int sa = s[3], da = old[3] * (255 - sa) / 255;
                    int a = sa + da;
                    for (int c = 0; c < 3; c++)
                        nw[c] = (unsigned char)(a ? (s[c] * sa + old[c] * da) / a : 0);
                    nw[3] = (unsigned char)(locka ? old[3] : a);
                } else {
                    if (s[1] < 128)
                        continue;
                    nw[0] = s[0];
                    nw[1] = locka ? old[1] : 255;
                }
                if (memcmp(nw, old, (size_t)bpp) == 0)
                    continue;
                unsigned char* d = l->put(x, y, &p.undo);
                if (!d)
                    continue;
                memcpy(d, nw, (size_t)bpp);
                dirty->add(x, y);
            }
    }
    p.undo.end();
    if (!dirty->empty())
        l->compact(*dirty);
    return true;
}

bool fx_apply(Picture& p, const Effect& e, const FxValues& v, const PaintState& st,
              const Mask* sel, int dither, Rect* dirty, char* err, size_t errlen,
              FxProgress* progress)
{
    *dirty = Rect();
    if (e.rgb_only() && p.mode() != MODE_RGB) {
        snprintf(err, errlen, "%s is for RGB pictures", e.name());
        return false;
    }
    if (p.cur()->locked) {
        snprintf(err, errlen, "The layer is locked");
        return false;
    }
    FxRun run;
    bool rgba = !e.indexed() || p.mode() == MODE_RGB;
    if (!run.begin(p, sel, st.clip, e.resizes() ? 0 : e.margin(v), rgba, e.resizes(), err,
                   errlen))
        return false;
    FxEnv env;
    run.env(p, st, v, &env);
    env.progress = progress;
    env.p0 = 0;
    env.p1 = 0.9;
    run.progress = progress;
    FxImage out;
    if (!e.apply(env, run.in, &out)) {
        snprintf(err, errlen, env.stopped ? "Stopped" : "Out of memory");
        return false;
    }
    return run.commit(p, out, e.resizes(), e.anchor(), dither, e.name(), dirty, err, errlen);
}

/* ---- colour helpers --------------------------------------------------------------- */

int clamp255(int v)
{
    return v < 0 ? 0 : v > 255 ? 255 : v;
}

int luma(const unsigned char* c)
{
    return (c[0] * 299 + c[1] * 587 + c[2] * 114 + 500) / 1000;
}

void rgb_to_hsl(int r, int g, int b, double* h, double* s, double* l)
{
    double rf = r / 255.0, gf = g / 255.0, bf = b / 255.0;
    double mx = rf > gf ? (rf > bf ? rf : bf) : (gf > bf ? gf : bf);
    double mn = rf < gf ? (rf < bf ? rf : bf) : (gf < bf ? gf : bf);
    *l = (mx + mn) / 2;
    double d = mx - mn;
    if (d < 1e-9) {
        *h = 0;
        *s = 0;
        return;
    }
    *s = *l > 0.5 ? d / (2 - mx - mn) : d / (mx + mn);
    double hh;
    if (mx == rf)
        hh = (gf - bf) / d + (gf < bf ? 6 : 0);
    else if (mx == gf)
        hh = (bf - rf) / d + 2;
    else
        hh = (rf - gf) / d + 4;
    *h = hh * 60;
}

namespace {

double hue_part(double p, double q, double t)
{
    if (t < 0)
        t += 1;
    if (t > 1)
        t -= 1;
    if (t < 1.0 / 6)
        return p + (q - p) * 6 * t;
    if (t < 0.5)
        return q;
    if (t < 2.0 / 3)
        return p + (q - p) * (2.0 / 3 - t) * 6;
    return p;
}

} /* namespace */

void hsl_to_rgb(double h, double s, double l, int* r, int* g, int* b)
{
    if (s <= 0) {
        *r = *g = *b = clamp255((int)floor(l * 255 + 0.5));
        return;
    }
    h = fmod(h, 360);
    if (h < 0)
        h += 360;
    h /= 360;
    double q = l < 0.5 ? l * (1 + s) : l + s - l * s;
    double p = 2 * l - q;
    *r = clamp255((int)floor(hue_part(p, q, h + 1.0 / 3) * 255 + 0.5));
    *g = clamp255((int)floor(hue_part(p, q, h) * 255 + 0.5));
    *b = clamp255((int)floor(hue_part(p, q, h - 1.0 / 3) * 255 + 0.5));
}

} /* namespace ttrp */
