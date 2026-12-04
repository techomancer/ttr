/*
 * Colour reduction (ti.h): Wu's quantizer (Xiaolin Wu, "Efficient
 * Statistical Computations for Optimal Color Quantization", Graphics
 * Gems II, 1991), the nearest palette entry, and remapping rows with a
 * dither.
 *
 * The quantizer keeps a histogram of 32 levels a channel and its
 * moments (the weights, the sums of each channel and of the squares),
 * made cumulative so that any box's sums are eight lookups. It splits
 * the box of largest variance where the two halves' variance is least,
 * until there are as many boxes as colours wanted; each box's mean is a
 * colour. The moments are doubles: exact to 2^53, where long is 32 bits
 * on IRIX n32 and C++98 has no long long.
 */
#include "ti.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

namespace ti {

namespace {

const int S = 33;                       /* 32 levels and a zero plane */

inline int at(int r, int g, int b)
{
    return (r * S + g) * S + b;
}

}

struct QuantBox {
    int r0, r1, g0, g1, b0, b1;         /* r0 < r <= r1, and so on */
};

namespace {

typedef QuantBox Box;

enum { RED, GREEN, BLUE };

double vol(const Box& c, const double* m)
{
    return m[at(c.r1, c.g1, c.b1)] - m[at(c.r1, c.g1, c.b0)] - m[at(c.r1, c.g0, c.b1)] +
           m[at(c.r1, c.g0, c.b0)] - m[at(c.r0, c.g1, c.b1)] + m[at(c.r0, c.g1, c.b0)] +
           m[at(c.r0, c.g0, c.b1)] - m[at(c.r0, c.g0, c.b0)];
}

/* The part of vol() that does not depend on the cut along dir. */
double bottom(const Box& c, int dir, const double* m)
{
    switch (dir) {
    case RED:
        return -m[at(c.r0, c.g1, c.b1)] + m[at(c.r0, c.g1, c.b0)] + m[at(c.r0, c.g0, c.b1)] -
               m[at(c.r0, c.g0, c.b0)];
    case GREEN:
        return -m[at(c.r1, c.g0, c.b1)] + m[at(c.r1, c.g0, c.b0)] + m[at(c.r0, c.g0, c.b1)] -
               m[at(c.r0, c.g0, c.b0)];
    default:
        return -m[at(c.r1, c.g1, c.b0)] + m[at(c.r1, c.g0, c.b0)] + m[at(c.r0, c.g1, c.b0)] -
               m[at(c.r0, c.g0, c.b0)];
    }
}

/* The rest, with the cut at pos. */
double top(const Box& c, int dir, int pos, const double* m)
{
    switch (dir) {
    case RED:
        return m[at(pos, c.g1, c.b1)] - m[at(pos, c.g1, c.b0)] - m[at(pos, c.g0, c.b1)] +
               m[at(pos, c.g0, c.b0)];
    case GREEN:
        return m[at(c.r1, pos, c.b1)] - m[at(c.r1, pos, c.b0)] - m[at(c.r0, pos, c.b1)] +
               m[at(c.r0, pos, c.b0)];
    default:
        return m[at(c.r1, c.g1, pos)] - m[at(c.r1, c.g0, pos)] - m[at(c.r0, c.g1, pos)] +
               m[at(c.r0, c.g0, pos)];
    }
}

/* Ordered dither: Bayer 8 x 8, 0 to 63. */
int bayer8(int x, int y)
{
    int xy = x ^ y, v = 0;
    for (int i = 0; i < 3; i++)
        v |= (((xy >> i) & 1) << (2 * (2 - i) + 1)) | (((y >> i) & 1) << (2 * (2 - i)));
    return v;
}

int clamp255(int v)
{
    return v < 0 ? 0 : v > 255 ? 255 : v;
}

} /* namespace */

/* ---- Quantizer ------------------------------------------------------------ */

Quantizer::Quantizer()
    : wt_(0), mr_(0), mg_(0), mb_(0), m2_(0), nexact_(0), many_(false), exact_built_(false)
{
    memset(slot_, 0, sizeof(slot_));
}

Quantizer::~Quantizer()
{
    free(wt_);
}

bool Quantizer::init()
{
    free(wt_);
    size_t n = (size_t)S * S * S;
    wt_ = (double*)calloc(n * 5, sizeof(double));
    if (!wt_)
        return false;
    mr_ = wt_ + n;
    mg_ = mr_ + n;
    mb_ = mg_ + n;
    m2_ = mb_ + n;
    nexact_ = 0;
    many_ = false;
    memset(slot_, 0, sizeof(slot_));
    return true;
}

void Quantizer::add(int r, int g, int b, double weight)
{
    if (!wt_)
        return;
    int i = at((r >> 3) + 1, (g >> 3) + 1, (b >> 3) + 1);
    wt_[i] += weight;
    mr_[i] += r * weight;
    mg_[i] += g * weight;
    mb_[i] += b * weight;
    m2_[i] += (double)(r * r + g * g + b * b) * weight;
    /* The distinct colours, while there are at most 256: a hash of
     * 0x1RRGGBB (0 is an empty slot). */
    if (many_)
        return;
    unsigned long key = 0x1000000UL | ((unsigned long)r << 16) | ((unsigned long)g << 8) |
                        (unsigned long)b;
    unsigned h = (unsigned)((key * 2654435761UL) >> 7) & (k_slots - 1);
    while (slot_[h] && slot_[h] != key)
        h = (h + 1) & (k_slots - 1);
    if (slot_[h])
        return;
    if (nexact_ == 256) {
        many_ = true;
        return;
    }
    slot_[h] = key;
    exact_[nexact_++] = key;
}

int Quantizer::build(int n, Palette* out)
{
    if (n < 1)
        n = 1;
    if (n > 256)
        n = 256;
    out->n = 0;
    if (!wt_)
        return 0;
    exact_built_ = !many_ && nexact_ <= n;
    if (exact_built_) {
        /* They fit: the colours themselves. */
        for (int k = 0; k < nexact_; k++) {
            unsigned char* e = out->c[k];
            e[0] = (unsigned char)(exact_[k] >> 16);
            e[1] = (unsigned char)(exact_[k] >> 8);
            e[2] = (unsigned char)exact_[k];
            e[3] = 255;
        }
        out->n = nexact_;
        return out->n;
    }

    /* The moments made cumulative: m[r][g][b] is the sum over the box
     * from 0 to r, g, b. */
    double* ms[5] = { wt_, mr_, mg_, mb_, m2_ };
    for (int k = 0; k < 5; k++) {
        double* m = ms[k];
        for (int r = 1; r < S; r++) {
            double area[S];
            for (int i = 0; i < S; i++)
                area[i] = 0;
            for (int g = 1; g < S; g++) {
                double line = 0;
                for (int b = 1; b < S; b++) {
                    line += m[at(r, g, b)];
                    area[b] += line;
                    m[at(r, g, b)] = m[at(r - 1, g, b)] + area[b];
                }
            }
        }
    }

    Box box[256];
    double var[256];
    box[0].r0 = box[0].g0 = box[0].b0 = 0;
    box[0].r1 = box[0].g1 = box[0].b1 = 32;
    int nbox = 1, next = 0;
    while (nbox < n) {
        if (split(box[next], &box[nbox])) {
            var[next] = variance(box[next]);
            var[nbox] = variance(box[nbox]);
            nbox++;
        } else {
            var[next] = 0;  /* cannot be split */
        }
        next = 0;
        double v = var[0];
        for (int k = 1; k < nbox; k++)
            if (var[k] > v) {
                v = var[k];
                next = k;
            }
        if (v <= 0)
            break;
    }
    int m = 0;
    for (int k = 0; k < nbox; k++) {
        double w = vol(box[k], wt_);
        if (w <= 0)
            continue;
        unsigned char* e = out->c[m++];
        e[0] = (unsigned char)clamp255((int)(vol(box[k], mr_) / w + 0.5));
        e[1] = (unsigned char)clamp255((int)(vol(box[k], mg_) / w + 0.5));
        e[2] = (unsigned char)clamp255((int)(vol(box[k], mb_) / w + 0.5));
        e[3] = 255;
    }
    out->n = m;
    /* The histogram is spent: build() again needs init() and add(). */
    free(wt_);
    wt_ = 0;
    return m;
}

double Quantizer::variance(const Box& c) const
{
    if ((c.r1 - c.r0) * (c.g1 - c.g0) * (c.b1 - c.b0) <= 1)
        return 0;
    double w = vol(c, wt_);
    if (w <= 0)
        return 0;
    double r = vol(c, mr_), g = vol(c, mg_), b = vol(c, mb_);
    return vol(c, m2_) - (r * r + g * g + b * b) / w;
}

/* Where along dir to cut c so that the halves' summed squares are
 * largest (their variance least): the gain, and the cut in *cut (-1 if
 * no cut leaves both halves something). */
double Quantizer::maximize(const Box& c, int dir, int first, int last, int* cut, double wr,
                           double wg, double wb, double ww) const
{
    double br = bottom(c, dir, mr_), bg = bottom(c, dir, mg_), bb = bottom(c, dir, mb_);
    double bw = bottom(c, dir, wt_);
    double best = 0;
    *cut = -1;
    for (int i = first; i < last; i++) {
        double hr = br + top(c, dir, i, mr_), hg = bg + top(c, dir, i, mg_);
        double hb = bb + top(c, dir, i, mb_), hw = bw + top(c, dir, i, wt_);
        if (hw <= 0)
            continue;
        double t = (hr * hr + hg * hg + hb * hb) / hw;
        hr = wr - hr;
        hg = wg - hg;
        hb = wb - hb;
        hw = ww - hw;
        if (hw <= 0)
            continue;
        t += (hr * hr + hg * hg + hb * hb) / hw;
        if (t > best) {
            best = t;
            *cut = i;
        }
    }
    return best;
}

bool Quantizer::split(Box& a, Box* b) const
{
    double wr = vol(a, mr_), wg = vol(a, mg_), wb = vol(a, mb_), ww = vol(a, wt_);
    int cr, cg, cb;
    double mr = maximize(a, RED, a.r0 + 1, a.r1, &cr, wr, wg, wb, ww);
    double mg = maximize(a, GREEN, a.g0 + 1, a.g1, &cg, wr, wg, wb, ww);
    double mb = maximize(a, BLUE, a.b0 + 1, a.b1, &cb, wr, wg, wb, ww);
    int dir;
    if (mr >= mg && mr >= mb) {
        dir = RED;
        if (cr < 0)
            return false;
    } else if (mg >= mr && mg >= mb) {
        dir = GREEN;
    } else {
        dir = BLUE;
    }
    if ((dir == GREEN && cg < 0) || (dir == BLUE && cb < 0))
        return false;
    *b = a;
    switch (dir) {
    case RED: a.r1 = b->r0 = cr; break;
    case GREEN: a.g1 = b->g0 = cg; break;
    default: a.b1 = b->b0 = cb; break;
    }
    return true;
}

/* ---- Nearest -------------------------------------------------------------- */

Nearest::Nearest() : n_(0), cache_(0) {}

Nearest::~Nearest()
{
    free(cache_);
}

namespace {

unsigned slot_of(unsigned long rgb)
{
    return (unsigned)((rgb * 2654435761UL) >> 9) & 511;
}

} /* namespace */

bool Nearest::init(const Palette& p)
{
    n_ = 0;
    for (int i = 0; i < p.n && i < 256; i++) {
        /* An entry with no alpha is the transparent one: not for opaque
         * colours, unless there is nothing else. */
        if (p.c[i][3] < 128)
            continue;
        memcpy(c_[n_], p.c[i], 3);
        idx_[n_++] = (unsigned char)i;
    }
    if (!n_) {
        for (int i = 0; i < p.n && i < 256; i++) {
            memcpy(c_[n_], p.c[i], 3);
            idx_[n_++] = (unsigned char)i;
        }
    }
    /* The palette's own colours, found exactly: 0x1RRGGBB and the entry
     * (the first of equal ones). */
    for (int i = 0; i < 512; i++)
        exact_[i] = 0;
    for (int k = 0; k < n_; k++) {
        unsigned long key = 0x1000000UL | ((unsigned long)c_[k][0] << 16) |
                            ((unsigned long)c_[k][1] << 8) | c_[k][2];
        unsigned h = slot_of(key);
        while (exact_[h] && exact_[h] != key)
            h = (h + 1) & 511;
        if (!exact_[h]) {
            exact_[h] = key;
            exact_idx_[h] = idx_[k];
        }
    }
    if (!cache_) {
        cache_ = (short*)malloc(sizeof(short) * 262144);
        if (!cache_)
            return false;
    }
    for (int i = 0; i < 262144; i++)
        cache_[i] = -1;
    return n_ > 0;
}

int Nearest::search(int r, int g, int b) const
{
    int best = 0;
    long bd = 0x7fffffffL;
    for (int k = 0; k < n_; k++) {
        long dr = r - c_[k][0], dg = g - c_[k][1], db = b - c_[k][2];
        long d = dr * dr + dg * dg + db * db;
        if (d < bd) {
            bd = d;
            best = k;
            if (!d)
                break;
        }
    }
    return best;
}

int Nearest::find(int r, int g, int b)
{
    if (!n_)
        return 0;
    unsigned long key = 0x1000000UL | ((unsigned long)r << 16) | ((unsigned long)g << 8) |
                        (unsigned long)b;
    for (unsigned h = slot_of(key); exact_[h]; h = (h + 1) & 511)
        if (exact_[h] == key)
            return exact_idx_[h];
    /* Else the entry nearest to the middle of the colour's cell of 6 bits
     * a channel (2 levels off at most). */
    int cell = ((r >> 2) << 12) | ((g >> 2) << 6) | (b >> 2);
    if (cache_[cell] < 0)
        cache_[cell] = (short)search((r & ~3) + 2, (g & ~3) + 2, (b & ~3) + 2);
    return idx_[cache_[cell]];
}

/* ---- Remapper ------------------------------------------------------------- */

Remapper::Remapper() : dither_(DITHER_NONE), w_(0), amount_(0), err_(0) {}

Remapper::~Remapper()
{
    free(err_);
}

bool Remapper::init(const Palette& p, int dither, int width)
{
    dither_ = dither;
    w_ = width;
    pal_ = p;
    if (!near_.init(p))
        return false;
    /* Ordered: a spread of the mean distance from an entry to its
     * nearest neighbour, about one step between colours. */
    double sum = 0;
    int cnt = 0;
    for (int i = 0; i < p.n && i < 256; i++) {
        long best = -1;
        for (int j = 0; j < p.n && j < 256; j++) {
            if (j == i)
                continue;
            long dr = p.c[i][0] - p.c[j][0], dg = p.c[i][1] - p.c[j][1];
            long db = p.c[i][2] - p.c[j][2];
            long d = dr * dr + dg * dg + db * db;
            if (d > 0 && (best < 0 || d < best))
                best = d;
        }
        if (best > 0) {
            sum += sqrt((double)best);
            cnt++;
        }
    }
    amount_ = cnt ? (int)(sum / cnt + 0.5) : 0;
    if (amount_ > 128)
        amount_ = 128;
    free(err_);
    err_ = 0;
    if (dither == DITHER_FS) {
        /* Two rows of errors (this one and the next), with a pixel's
         * room at each end, in 16ths. */
        err_ = (int*)calloc((size_t)(width + 2) * 6, sizeof(int));
        if (!err_)
            return false;
    }
    return true;
}

void Remapper::row(const unsigned char* rgba, int y, unsigned char* index, unsigned char* cover)
{
    if (dither_ != DITHER_FS) {
        for (int x = 0; x < w_; x++) {
            const unsigned char* s = rgba + x * 4;
            if (s[3] < 128) {
                index[x] = 0;
                cover[x] = 0;
                continue;
            }
            int r = s[0], g = s[1], b = s[2];
            if (dither_ == DITHER_ORDERED) {
                int d = ((bayer8(x, y) * 2 + 1) * amount_) / 128 - amount_ / 2;
                r = clamp255(r + d);
                g = clamp255(g + d);
                b = clamp255(b + d);
            }
            index[x] = (unsigned char)near_.find(r, g, b);
            cover[x] = 255;
        }
        return;
    }
    /* Floyd-Steinberg, each row the other way (serpentine). */
    int* cur = err_ + ((y & 1) ? (w_ + 2) * 3 : 0);
    int* nxt = err_ + ((y & 1) ? 0 : (w_ + 2) * 3);
    memset(nxt, 0, sizeof(int) * (size_t)(w_ + 2) * 3);
    bool back = (y & 1) != 0;
    int dir = back ? -1 : 1;
    for (int k = 0; k < w_; k++) {
        int x = back ? w_ - 1 - k : k;
        const unsigned char* s = rgba + x * 4;
        int* e = cur + (x + 1) * 3;
        if (s[3] < 128) {
            index[x] = 0;
            cover[x] = 0;
            continue;
        }
        int v[3];
        for (int c = 0; c < 3; c++)
            v[c] = clamp255(s[c] + (e[c] >= 0 ? e[c] + 8 : e[c] - 7) / 16);
        int i = near_.find(v[0], v[1], v[2]);
        index[x] = (unsigned char)i;
        cover[x] = 255;
        const unsigned char* got = pal_.c[i];
        for (int c = 0; c < 3; c++) {
            int q = v[c] - got[c];
            cur[(x + 1 + dir) * 3 + c] += q * 7;
            nxt[(x + 1 - dir) * 3 + c] += q * 3;
            nxt[(x + 1) * 3 + c] += q * 5;
            nxt[(x + 1 + dir) * 3 + c] += q;
        }
    }
}

} /* namespace ti */
