/* The picture's colours on the screen (xcolors.h). */
#include "xcolors.h"
#include "paint.h"
#include "picture.h"

#include <stdio.h>
#include <string.h>
#include <X11/Xutil.h>

namespace ttrp {

namespace {

const int k_bayer4[4][4] = {
    { 0, 8, 2, 10 }, { 12, 4, 14, 6 }, { 3, 11, 1, 9 }, { 15, 7, 13, 5 }
};

/* The deepest visual of a class among the depths given (0: any), or 0. */
bool find_visual(Display* dpy, int screen, int cls, const int* depths, XVisualInfo* out)
{
    XVisualInfo tmpl;
    tmpl.screen = screen;
    tmpl.c_class = cls;
    int n = 0;
    XVisualInfo* v = XGetVisualInfo(dpy, VisualScreenMask | VisualClassMask, &tmpl, &n);
    if (!v)
        return false;
    int best = -1;
    for (int d = 0; depths[d]; d++) {
        for (int i = 0; i < n; i++) {
            if (v[i].depth != depths[d] || v[i].colormap_size < 256)
                continue;
            /* The default visual first, among equals. */
            if (best < 0 || v[i].visual == DefaultVisual(dpy, screen))
                best = i;
        }
        if (best >= 0)
            break;
    }
    if (best >= 0)
        *out = v[best];
    XFree(v);
    return best >= 0;
}

const int k_ci_depths[] = { 12, 8, 0 };
const int k_true_depths[] = { 24, 32, 30, 16, 15, 0 };

int bits_of(unsigned long m, int* shift)
{
    int s = 0, b = 0;
    while (m && !(m & 1)) {
        m >>= 1;
        s++;
    }
    while (m & 1) {
        m >>= 1;
        b++;
    }
    *shift = s;
    return b;
}

} /* namespace */

namespace {

unsigned long g_overlay_rgb[OV_COUNT] = {
    0x3a3a3a,   /* OV_OUTSIDE */
    0xcccccc,   /* OV_CHECK_LIGHT */
    0x999999,   /* OV_CHECK_DARK */
    0xf0f0f0,   /* OV_FRAME */
    0x00b0b0,   /* OV_GRID */
    0x000000,   /* OV_BLACK */
    0xffffff,   /* OV_WHITE */
    0xa8a69e,   /* OV_UI_FACE */
    0xe8e6de,   /* OV_UI_LIGHT */
    0x585650,   /* OV_UI_DARK */
    0x101010,   /* OV_UI_INK */
    0x6e6c66,   /* OV_UI_DIM */
    0x305890,   /* OV_UI_ACC */
    0xffffff    /* OV_UI_ACC_INK */
};

} /* namespace */

unsigned long overlay_rgb(int o)
{
    return o >= 0 && o < OV_COUNT ? g_overlay_rgb[o] : 0xffffff;
}

void set_overlay_rgb(int o, unsigned long rgb)
{
    if (o >= 0 && o < OV_COUNT)
        g_overlay_rgb[o] = rgb & 0xffffff;
}

unsigned long ViewColors::mix(unsigned long under, unsigned long over, int level, int x,
                              int y) const
{
    if (level >= 16)
        return over;
    if (level <= 0)
        return under;
    if (ci_)
        return k_bayer4[y & 3][x & 3] < level ? over : under;
    unsigned long out = 0;
    for (int c = 0; c < 3; c++) {
        unsigned long m = chan_[c][255];
        if (!m)
            continue;
        int shift = chan_shift_[c];
        unsigned long a = (under & m) >> shift, b = (over & m) >> shift;
        out |= (((a * (unsigned long)(16 - level) + b * (unsigned long)level) >> 4) << shift) & m;
    }
    return out;
}

ViewColors::ViewColors()
    : dpy_(0), visual_(0), depth_(0), cmap_(0), own_cmap_(false), ci_(false), entries_(0),
      mode_(MODE_INDEXED), levels_(0), pick_levels_(0), pick_base_(0), pal_n_(0)
{
    memset(pal_, 0, sizeof(pal_));
    memset(near_, 0xff, sizeof(near_));
    name_[0] = 0;
    memset(chan_, 0, sizeof(chan_));
    memset(dither_, 0, sizeof(dither_));
    memset(index_, 0, sizeof(index_));
    memset(overlay_, 0, sizeof(overlay_));
    chan_shift_[0] = chan_shift_[1] = chan_shift_[2] = 0;
}

ViewColors::~ViewColors()
{
    if (own_cmap_ && dpy_)
        XFreeColormap(dpy_, cmap_);
}

bool ViewColors::init(Display* dpy, int screen, const char* choice, bool rgb)
{
    dpy_ = dpy;
    XVisualInfo vi;
    bool found = false;
    if (!choice)
        choice = "auto";
    if (strcmp(choice, "default") == 0) {
        XVisualInfo tmpl;
        tmpl.visualid = XVisualIDFromVisual(DefaultVisual(dpy, screen));
        int n = 0;
        XVisualInfo* v = XGetVisualInfo(dpy, VisualIDMask, &tmpl, &n);
        if (v && n > 0) {
            vi = v[0];
            found = vi.c_class == PseudoColor || vi.c_class == TrueColor ||
                    vi.c_class == DirectColor;
        }
        if (v)
            XFree(v);
    } else {
        bool ci_first = strcmp(choice, "ci") == 0 || (strcmp(choice, "truecolor") != 0 && !rgb);
        if (ci_first)
            found = find_visual(dpy, screen, PseudoColor, k_ci_depths, &vi) ||
                    find_visual(dpy, screen, TrueColor, k_true_depths, &vi);
        else
            found = find_visual(dpy, screen, TrueColor, k_true_depths, &vi) ||
                    find_visual(dpy, screen, PseudoColor, k_ci_depths, &vi);
    }
    if (!found)
        return false;
    visual_ = vi.visual;
    depth_ = vi.depth;
    ci_ = vi.c_class == PseudoColor;
    if (ci_) {
        entries_ = vi.colormap_size > 4096 ? 4096 : vi.colormap_size;
        cmap_ = XCreateColormap(dpy, RootWindow(dpy, screen), visual_, AllocAll);
        own_cmap_ = true;
        sprintf(name_, "%d-bit CI", depth_);
    } else {
        if (visual_ == DefaultVisual(dpy, screen)) {
            cmap_ = DefaultColormap(dpy, screen);
        } else {
            cmap_ = XCreateColormap(dpy, RootWindow(dpy, screen), visual_, AllocNone);
            own_cmap_ = true;
        }
        unsigned long masks[3] = { vi.red_mask, vi.green_mask, vi.blue_mask };
        for (int c = 0; c < 3; c++) {
            int shift;
            int bits = bits_of(masks[c], &shift);
            chan_shift_[c] = shift;
            for (int v = 0; v < 256; v++) {
                unsigned long x = (unsigned long)v;
                x = bits >= 8 ? (x << (bits - 8)) | (x >> (16 - bits > 0 ? 16 - bits : 0))
                              : x >> (8 - bits);
                chan_[c][v] = (x & ((1UL << bits) - 1)) << shift;
            }
        }
        sprintf(name_, "%d-bit %s", depth_, vi.c_class == TrueColor ? "TrueColor" : "DirectColor");
    }
    return true;
}

unsigned long ViewColors::true_pixel(unsigned long rgb) const
{
    return chan_[0][(rgb >> 16) & 255] | chan_[1][(rgb >> 8) & 255] | chan_[2][rgb & 255];
}

/* The levels a channel dithers to, threshold by threshold (Bayer 4 x 4,
 * the threshold of x, y at [y & 3][x & 3]). */
static void make_dither(unsigned char d[16][256], int L)
{
    for (int y = 0; y < 4; y++)
        for (int x = 0; x < 4; x++) {
            int t = k_bayer4[y][x];
            for (int c = 0; c < 256; c++) {
                int v = c * (L - 1);
                int lo = v / 255, frac = v % 255;
                if (lo < L - 1 && frac * 16 > t * 255 + 127)
                    lo++;
                d[(y << 2) | x][c] = (unsigned char)lo;
            }
        }
}

unsigned long ViewColors::nearest_pixel(int r, int g, int b) const
{
    int key = ((r >> 4) << 8) | ((g >> 4) << 4) | (b >> 4);
    if (near_[key] < 0) {
        int best = 0;
        long bd = 0x7fffffffL;
        int rr = (r & 0xf0) | 8, gg = (g & 0xf0) | 8, bb = (b & 0xf0) | 8;
        for (int i = 0; i < pal_n_; i++) {
            long dr = pal_[i][0] - rr, dg = pal_[i][1] - gg, db = pal_[i][2] - bb;
            long d = dr * dr * 3 + dg * dg * 4 + db * db * 2;
            if (d < bd) {
                bd = d;
                best = i;
            }
        }
        near_[key] = (short)best;
    }
    return index_[near_[key]];
}

void ViewColors::set_colors(Mode m, const Colors& c)
{
    mode_ = m;
    pal_n_ = c.pal.n > 0 ? c.pal.n : 256;
    for (int i = 0; i < 256; i++)
        memcpy(pal_[i], c.pal.c[i], 3);
    memset(near_, 0xff, sizeof(near_));
    pick_levels_ = 0;
    if (!ci_) {
        levels_ = 0;
        for (int i = 0; i < 256; i++) {
            const unsigned char* e = c.pal.c[i];
            index_[i] = chan_[0][e[0]] | chan_[1][e[1]] | chan_[2][e[2]];
        }
        for (int o = 0; o < OV_COUNT; o++)
            overlay_[o] = true_pixel(overlay_rgb(o));
        return;
    }
    /* What each colormap entry is to be: -1 for none (left as it is). */
    static XColor xc[4096];
    int n = 0;
    if (m == MODE_INDEXED) {
        levels_ = 0;
        for (int i = 0; i < 256 && i < entries_; i++) {
            const unsigned char* e = c.pal.c[i];
            index_[i] = (unsigned long)i;
            xc[n].pixel = (unsigned long)i;
            xc[n].red = (unsigned short)(e[0] * 257);
            xc[n].green = (unsigned short)(e[1] * 257);
            xc[n].blue = (unsigned short)(e[2] * 257);
            n++;
        }
        /* In 12-bit, a small cube past the palette for the palette
         * editor's colour fields. */
        if (entries_ >= 4096) {
            pick_levels_ = 12;
            pick_base_ = 256;
            int L = pick_levels_;
            make_dither(dither_, L);
            for (int i = 0; i < L * L * L; i++) {
                int r = i / (L * L), g = (i / L) % L, b = i % L;
                xc[n].pixel = (unsigned long)(pick_base_ + i);
                xc[n].red = (unsigned short)(r * 65535 / (L - 1));
                xc[n].green = (unsigned short)(g * 65535 / (L - 1));
                xc[n].blue = (unsigned short)(b * 65535 / (L - 1));
                n++;
            }
        }
        /* The overlays: a bank of their own, else the entries past the
         * palette, else the nearest. */
        int base = -1;
        if (entries_ >= 4096)
            base = 3840;
        else if (c.pal.n + OV_COUNT <= 256 && entries_ >= 256)
            base = 256 - OV_COUNT;
        for (int o = 0; o < OV_COUNT; o++) {
            unsigned long rgb = overlay_rgb(o);
            if (base < 0) {
                int hi = c.pal.n > 0 ? c.pal.n - 1 : 255;
                overlay_[o] = (unsigned long)nearest_entry(c, (int)(rgb >> 16) & 255,
                                                           (int)(rgb >> 8) & 255, (int)rgb & 255,
                                                           0, hi);
                continue;
            }
            overlay_[o] = (unsigned long)(base + o);
            if (base + o < 256) {
                /* Replaces the palette's (unused) entry. */
                for (int k = 0; k < n; k++)
                    if (xc[k].pixel == overlay_[o]) {
                        xc[k] = xc[n - 1];
                        n--;
                        break;
                    }
            }
            xc[n].pixel = overlay_[o];
            xc[n].red = (unsigned short)(((rgb >> 16) & 255) * 257);
            xc[n].green = (unsigned short)(((rgb >> 8) & 255) * 257);
            xc[n].blue = (unsigned short)((rgb & 255) * 257);
            n++;
        }
    } else {
        /* A cube; the overlays are its nearest colours, or past it. */
        levels_ = entries_ >= 4096 ? 16 : 6;
        int L = levels_;
        make_dither(dither_, L);
        for (int i = 0; i < L * L * L; i++) {
            int r = i / (L * L), g = (i / L) % L, b = i % L;
            xc[n].pixel = (unsigned long)i;
            xc[n].red = (unsigned short)(r * 65535 / (L - 1));
            xc[n].green = (unsigned short)(g * 65535 / (L - 1));
            xc[n].blue = (unsigned short)(b * 65535 / (L - 1));
            n++;
        }
        for (int o = 0; o < OV_COUNT; o++) {
            unsigned long rgb = overlay_rgb(o);
            if (L * L * L + OV_COUNT <= entries_) {
                overlay_[o] = (unsigned long)(L * L * L + o);
                xc[n].pixel = overlay_[o];
                xc[n].red = (unsigned short)(((rgb >> 16) & 255) * 257);
                xc[n].green = (unsigned short)(((rgb >> 8) & 255) * 257);
                xc[n].blue = (unsigned short)((rgb & 255) * 257);
                n++;
            } else {
                unsigned long idx = 0;
                for (int k = 2; k >= 0; k--) {
                    int v = (int)(rgb >> (8 * k)) & 255;
                    idx = idx * (unsigned long)L + (unsigned long)((v * (L - 1) + 127) / 255);
                }
                overlay_[o] = idx;
            }
        }
        for (int i = 0; i < 256; i++) {
            const unsigned char* e = c.pal.c[i];
            index_[i] = cube_pixel(e[0], e[1], e[2], 0, 0);
        }
    }
    for (int k = 0; k < n; k++)
        xc[k].flags = DoRed | DoGreen | DoBlue;
    XStoreColors(dpy_, cmap_, xc, n);
}

void ViewColors::show_entries(const Colors& c)
{
    if (mode_ != MODE_INDEXED)
        return;
    int n = c.pal.n > 0 ? c.pal.n : 256;
    if (!ci_) {
        for (int i = 0; i < n; i++) {
            const unsigned char* e = c.pal.c[i];
            index_[i] = chan_[0][e[0]] | chan_[1][e[1]] | chan_[2][e[2]];
        }
        return;
    }
    XColor xc[256];
    int k = 0;
    for (int i = 0; i < n && i < entries_; i++) {
        /* An entry the overlays took stays theirs. */
        bool ov = false;
        for (int o = 0; o < OV_COUNT && !ov; o++)
            ov = overlay_[o] == (unsigned long)i && i >= c.pal.n;
        if (ov)
            continue;
        const unsigned char* e = c.pal.c[i];
        xc[k].pixel = (unsigned long)i;
        xc[k].red = (unsigned short)(e[0] * 257);
        xc[k].green = (unsigned short)(e[1] * 257);
        xc[k].blue = (unsigned short)(e[2] * 257);
        xc[k].flags = DoRed | DoGreen | DoBlue;
        k++;
    }
    XStoreColors(dpy_, cmap_, xc, k);
}

} /* namespace ttrp */
