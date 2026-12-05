/*
 * The filters (DESIGN.md section 10): blur and sharpen, on RGBA with
 * the alpha premultiplied, so clear pixels lend no colour. Indexed
 * pictures get them through an RGBA copy, mapped back (effect.h).
 */
#include "effect.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

namespace ttrp {

namespace {

/* Three box blurs of radius r each way, which is close to a Gaussian:
 * in to out (w x h x 4 ints, premultiplied), the edges repeated. */
bool box(int* buf, int* tmp, int w, int h, int r, bool across, const FxEnv& env)
{
    int n = across ? w : h, lines = across ? h : w;
    int step = across ? 4 : w * 4, next = across ? w * 4 : 4;
    int span = 2 * r + 1;
    /* A multiply, not a divide, a pixel: MIPS divides slowly. */
    double inv = 1.0 / span;
    for (int l = 0; l < lines; l++) {
        if ((l & 15) == 0 && !env.tick(l, lines))
            return false;
        int* line = buf + l * next;
        for (int c = 0; c < 4; c++) {
            long sum = 0;
            for (int i = -r; i <= r; i++) {
                int k = i < 0 ? 0 : i >= n ? n - 1 : i;
                sum += line[k * step + c];
            }
            for (int i = 0; i < n; i++) {
                tmp[i] = (int)(sum * inv + 0.5);
                int out_k = i - r, in_k = i + r + 1;
                out_k = out_k < 0 ? 0 : out_k;
                in_k = in_k >= n ? n - 1 : in_k;
                sum += line[in_k * step + c] - line[out_k * step + c];
            }
            for (int i = 0; i < n; i++)
                line[i * step + c] = tmp[i];
        }
    }
    return true;
}

/* in blurred by radius r into the premultiplied ints buf; env's bar
 * from f0 to f1. False if out of memory or stopped. */
bool blurred(const FxImage& in, int r, int* buf, const FxEnv& env, double f0, double f1)
{
    int n = in.w > in.h ? in.w : in.h;
    int* tmp = (int*)malloc(sizeof(int) * (size_t)n);
    if (!tmp)
        return false;
    size_t np = (size_t)in.w * in.h;
    for (size_t i = 0; i < np; i++) {
        const unsigned char* p = in.px + i * 4;
        int a = p[3];
        buf[i * 4] = p[0] * a;
        buf[i * 4 + 1] = p[1] * a;
        buf[i * 4 + 2] = p[2] * a;
        buf[i * 4 + 3] = a * 255;
    }
    FxEnv part = env;
    bool ok = true;
    for (int k = 0; k < 6 && ok; k++) {
        part.p0 = env.p0 + (env.p1 - env.p0) * (f0 + (f1 - f0) * k / 6);
        part.p1 = env.p0 + (env.p1 - env.p0) * (f0 + (f1 - f0) * (k + 1) / 6);
        ok = box(buf, tmp, in.w, in.h, r, (k & 1) == 0, part);
    }
    if (!ok)
        env.stopped = true;
    free(tmp);
    return ok;
}

/* ---- blur ---- */

const FxParam k_blur[] = { { FXP_INT, "RADIUS", "Radius", 1, 16, 1, 0 } };

class Blur : public FxBase {
public:
    Blur() : FxBase("Blur", k_blur, 1) {}
    int margin(const FxValues& v) const { return 3 * v.i(0); }
    bool apply(const FxEnv& env, const FxImage& in, FxImage* out) const
    {
        if (!out->alloc(in.w, in.h, 4))
            return false;
        int* buf = (int*)malloc(sizeof(int) * 4 * (size_t)in.w * in.h);
        if (!buf || !blurred(in, env.values.i(0), buf, env, 0, 0.95)) {
            free(buf);
            return false;
        }
        size_t np = (size_t)in.w * in.h;
        for (size_t i = 0; i < np; i++) {
            unsigned char* d = out->px + i * 4;
            int a = buf[i * 4 + 3];
            if (a < 255) {
                memset(d, 0, 4);
                continue;
            }
            for (int c = 0; c < 3; c++)
                d[c] = (unsigned char)clamp255((buf[i * 4 + c] * 255 + a / 2) / a);
            d[3] = (unsigned char)clamp255((a + 127) / 255);
        }
        free(buf);
        return true;
    }
};

/* ---- sharpen: the unsharp mask ---- */

const FxParam k_sharp[] = { { FXP_INT, "AMOUNT", "Amount (%)", 10, 300, 100, 0 },
                            { FXP_INT, "RADIUS", "Radius", 1, 8, 1, 0 } };

class Sharpen : public FxBase {
public:
    Sharpen() : FxBase("Sharpen", k_sharp, 2) {}
    int margin(const FxValues& v) const { return 3 * v.i(1); }
    bool apply(const FxEnv& env, const FxImage& in, FxImage* out) const
    {
        if (!copy_in(in, out))
            return false;
        int* buf = (int*)malloc(sizeof(int) * 4 * (size_t)in.w * in.h);
        if (!buf || !blurred(in, env.values.i(1), buf, env, 0, 0.95)) {
            free(buf);
            return false;
        }
        int amount = env.values.i(0);
        size_t np = (size_t)in.w * in.h;
        for (size_t i = 0; i < np; i++) {
            unsigned char* d = out->px + i * 4;
            int a = buf[i * 4 + 3];
            if (!d[3] || a <= 0)
                continue;
            for (int c = 0; c < 3; c++) {
                int soft = (buf[i * 4 + c] * 255 + a / 2) / a;
                d[c] = (unsigned char)clamp255(d[c] + (d[c] - soft) * amount / 100);
            }
        }
        free(buf);
        return true;
    }
};

const Blur k_blur_fx;
const Sharpen k_sharp_fx;

const Effect* const k_all[] = { &k_blur_fx, &k_sharp_fx };

} /* namespace */

const Effect* fx_filter_effect(int i)
{
    return i >= 0 && i < (int)(sizeof(k_all) / sizeof(k_all[0])) ? k_all[i] : 0;
}

} /* namespace ttrp */
