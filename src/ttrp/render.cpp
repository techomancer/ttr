/* Drawing a picture into a window (render.h). */
#include "render.h"
#include "picture.h"
#include "xcolors.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

namespace ttrp {

namespace {

bool host_msb()
{
    unsigned int one = 1;
    return *(unsigned char*)&one == 0;
}

/* The server's byte order for this frame. */
bool frame_msb(const tw::ClientImage* f)
{
    return host_msb() != f->swapped();
}

void store(char* row, int x, unsigned long p, int bpp, bool swap, bool msb)
{
    switch (bpp) {
    case 8:
        ((unsigned char*)row)[x] = (unsigned char)p;
        break;
    case 16: {
        unsigned short v = (unsigned short)p;
        if (swap)
            v = (unsigned short)((v >> 8) | (v << 8));
        ((unsigned short*)row)[x] = v;
        break;
    }
    case 24: {
        unsigned char* o = (unsigned char*)row + x * 3;
        o[msb ? 2 : 0] = (unsigned char)p;
        o[1] = (unsigned char)(p >> 8);
        o[msb ? 0 : 2] = (unsigned char)(p >> 16);
        break;
    }
    case 32: {
        unsigned int v = (unsigned int)p;
        if (swap)
            v = (v >> 24) | ((v >> 8) & 0xff00) | ((v << 8) & 0xff0000) | (v << 24);
        ((unsigned int*)row)[x] = v;
        break;
    }
    default:
        break;
    }
}

/* n pixels p from x on. */
void store_run(char* row, int x, int n, unsigned long p, int bpp, bool swap, bool msb)
{
    int i;
    switch (bpp) {
    case 8:
        memset(row + x, (int)(p & 255), (size_t)n);
        break;
    case 16: {
        unsigned short v = (unsigned short)p;
        if (swap)
            v = (unsigned short)((v >> 8) | (v << 8));
        unsigned short* o = (unsigned short*)row + x;
        for (i = 0; i < n; i++)
            o[i] = v;
        break;
    }
    case 32: {
        unsigned int v = (unsigned int)p;
        if (swap)
            v = (v >> 24) | ((v >> 8) & 0xff00) | ((v << 8) & 0xff0000) | (v << 24);
        unsigned int* o = (unsigned int*)row + x;
        for (i = 0; i < n; i++)
            o[i] = v;
        break;
    }
    default:
        for (i = 0; i < n; i++)
            store(row, x + i, p, bpp, swap, msb);
        break;
    }
}

/* Buffers kept between calls (ttrp is single-threaded). */
struct Scratch {
    unsigned char* buf;
    size_t buf_size;
    int* xmap;
    int* runs;                  /* 3 a run: first column, length, picture column */
    int cols;
    Scratch() : buf(0), buf_size(0), xmap(0), runs(0), cols(0) {}
    bool want(size_t bytes, int ncols)
    {
        if (bytes > buf_size) {
            unsigned char* b = (unsigned char*)realloc(buf, bytes);
            if (!b)
                return false;
            buf = b;
            buf_size = bytes;
        }
        if (ncols > cols) {
            int* m = (int*)realloc(xmap, sizeof(int) * (size_t)ncols);
            if (!m)
                return false;
            xmap = m;
            int* rn = (int*)realloc(runs, sizeof(int) * 3 * (size_t)ncols);
            if (!rn)
                return false;
            runs = rn;
            cols = ncols;
        }
        return true;
    }
};
Scratch g_scratch;

bool grid_line(int p, int origin, int step, int gap)
{
    int period = step + gap;
    if (period <= 0)
        return false;
    int m = (p - origin) % period;
    if (m < 0)
        m += period;
    return m == 0 || (gap > 0 && m == step);
}

} /* namespace */

Rect ViewGeom::to_win(const Rect& r) const
{
    if (r.empty())
        return Rect();
    int x0 = to_win_x(r.x), y0 = to_win_y(r.y);
    /* The end: the window pixel after the last one showing the rect's
     * last pixel. Shrunk, a pixel may share a window pixel. */
    int x1 = area.x + ox + floor_div((r.x + r.w) * num + den - 1, den);
    int y1 = area.y + oy + floor_div((r.y + r.h) * num + den - 1, den);
    Rect w(x0, y0, x1 - x0, y1 - y0);
    w.clip(area);
    return w;
}

Rect ViewGeom::to_pic(const Rect& r) const
{
    if (r.empty())
        return Rect();
    int x0 = to_pic_x(r.x), y0 = to_pic_y(r.y);
    int x1 = to_pic_x(r.x + r.w - 1), y1 = to_pic_y(r.y + r.h - 1);
    return Rect(x0, y0, x1 - x0 + 1, y1 - y0 + 1);
}

void ViewGeom::zoom_name(char* buf) const
{
    sprintf(buf, "%d:%d", num, den);
}

void put_pixel(tw::ClientImage* frame, int x, int y, unsigned long p)
{
    if (!frame->image() || x < 0 || y < 0 || x >= frame->width() || y >= frame->height())
        return;
    store(frame->row(y), x, p, frame->bits_per_pixel(), frame->swapped(), frame_msb(frame));
}

unsigned long get_pixel(const tw::ClientImage* frame, int x, int y)
{
    if (!frame->image() || x < 0 || y < 0 || x >= frame->width() || y >= frame->height())
        return 0;
    const char* row = frame->row(y);
    bool swap = frame->swapped();
    switch (frame->bits_per_pixel()) {
    case 8:
        return ((const unsigned char*)row)[x];
    case 16: {
        unsigned short v = ((const unsigned short*)row)[x];
        if (swap)
            v = (unsigned short)((v >> 8) | (v << 8));
        return v;
    }
    case 24: {
        const unsigned char* o = (const unsigned char*)row + x * 3;
        bool msb = frame_msb(frame);
        return (unsigned long)o[msb ? 2 : 0] | ((unsigned long)o[1] << 8) |
               ((unsigned long)o[msb ? 0 : 2] << 16);
    }
    case 32: {
        unsigned int v = ((const unsigned int*)row)[x];
        if (swap)
            v = (v >> 24) | ((v >> 8) & 0xff00) | ((v << 8) & 0xff0000) | (v << 24);
        return v;
    }
    default:
        return 0;
    }
}

void fill_frame(tw::ClientImage* frame, const Rect& r0, unsigned long p)
{
    if (!frame->image())
        return;
    Rect r = r0;
    r.clip(Rect(0, 0, frame->width(), frame->height()));
    if (r.empty())
        return;
    int bpp = frame->bits_per_pixel();
    bool swap = frame->swapped(), msb = frame_msb(frame);
    for (int y = r.y; y < r.y + r.h; y++)
        store_run(frame->row(y), r.x, r.w, p, bpp, swap, msb);
}

void render(const Picture& p, const ViewColors& vc, const ViewGeom& g, Rect r, const Grid* grid,
            tw::ClientImage* frame)
{
    if (!frame->image())
        return;
    r.clip(g.area);
    r.clip(Rect(0, 0, frame->width(), frame->height()));
    if (r.empty())
        return;
    const int bpp = frame->bits_per_pixel();
    const bool swap = frame->swapped(), msb = frame_msb(frame);
    const bool indexed = p.mode() == MODE_INDEXED;
    const int pb = indexed ? 2 : 4;
    const unsigned long outside = vc.overlay(OV_OUTSIDE);

    /* Which picture column each window column shows. */
    if (!g_scratch.want(0, r.w))
        return;
    int lo = -1, hi = -1;
    int i;
    for (i = 0; i < r.w; i++) {
        int px = g.to_pic_x(r.x + i);
        if (px < 0 || px >= p.width()) {
            g_scratch.xmap[i] = -1;
            continue;
        }
        g_scratch.xmap[i] = px;
        if (lo < 0)
            lo = px;
        hi = px;
    }
    if (lo < 0) {
        fill_frame(frame, r, outside);
        return;
    }
    const int sw = hi - lo + 1;
    /* The runs of window columns showing one picture column (or the
     * outside), the same on every row. */
    int nruns = 0;
    for (i = 0; i < r.w; i++) {
        int xm = g_scratch.xmap[i] >= 0 ? g_scratch.xmap[i] - lo : -1;
        if (nruns && g_scratch.runs[3 * nruns - 1] == xm) {
            g_scratch.runs[3 * nruns - 2]++;
            continue;
        }
        int* run = g_scratch.runs + 3 * nruns;
        run[0] = i;
        run[1] = 1;
        run[2] = xm;
        nruns++;
    }
    /* Picture rows a strip at a time, about 256 K pixels. */
    int strip_rows = 262144 / sw;
    if (strip_rows < 1)
        strip_rows = 1;
    if (!g_scratch.want((size_t)sw * (size_t)pb * (size_t)strip_rows, r.w))
        return;
    int strip_y = 0, strip_h = 0;
    const bool show_grid = grid && grid->on();
    const bool dithers = vc.ci() && !indexed;
    const unsigned long grid_px = vc.overlay(OV_GRID);
    /* The first run starts a picture column unless the column began left
     * of r. */
    const bool first_starts = g.to_pic_x(r.x - 1) != g.to_pic_x(r.x);
    int prev_py = -1, prev_wy = -100;
    for (int wy = r.y; wy < r.y + r.h; wy++) {
        char* row = frame->row(wy);
        int py = g.to_pic_y(wy);
        if (py < 0 || py >= p.height()) {
            store_run(row, r.x, r.w, outside, bpp, swap, msb);
            prev_py = -1;
            continue;
        }
        bool hline = show_grid && py != g.to_pic_y(wy - 1) &&
                     grid_line(py, grid->y, grid->h, grid->gap_y);
        if (hline) {
            for (int k = 0; k < nruns; k++) {
                const int* run = g_scratch.runs + 3 * k;
                store_run(row, r.x + run[0], run[1], run[2] < 0 ? outside : grid_px, bpp, swap,
                          msb);
            }
            prev_py = -1;
            continue;
        }
        if (py == prev_py && !dithers && (wy >> 3) == (prev_wy >> 3)) {
            /* The same pixels as the row above. */
            memcpy(row + (size_t)r.x * (size_t)bpp / 8, frame->row(wy - 1) + (size_t)r.x * bpp / 8,
                   (size_t)r.w * (size_t)bpp / 8);
            continue;
        }
        if (py < strip_y || py >= strip_y + strip_h) {
            strip_y = py;
            strip_h = strip_rows;
            if (strip_y + strip_h > p.height())
                strip_h = p.height() - strip_y;
            if (indexed)
                p.composite_index(Rect(lo, strip_y, sw, strip_h), g_scratch.buf, sw * 2);
            else
                p.composite(Rect(lo, strip_y, sw, strip_h), g_scratch.buf, sw * 4);
        }
        const unsigned char* src = g_scratch.buf + (size_t)(py - strip_y) * (size_t)sw * pb;
        for (int k = 0; k < nruns; k++) {
            const int* run = g_scratch.runs + 3 * k;
            int wx = r.x + run[0], n = run[1], xm = run[2];
            if (xm < 0) {
                store_run(row, wx, n, outside, bpp, swap, msb);
                continue;
            }
            if (show_grid && (k > 0 || first_starts) &&
                grid_line(xm + lo, grid->x, grid->w, grid->gap_x)) {
                store(row, wx, grid_px, bpp, swap, msb);
                wx++;
                if (--n == 0)
                    continue;
            }
            const unsigned char* s = src + xm * pb;
            /* One pixel for the run, unless dithered or over the
             * checkerboard. */
            if (indexed && s[1]) {
                store_run(row, wx, n, vc.index_pixel(s[0]), bpp, swap, msb);
                continue;
            }
            if (!indexed && s[3] == 255 && !dithers) {
                store_run(row, wx, n, vc.rgb_pixel(s[0], s[1], s[2], wx, wy), bpp, swap, msb);
                continue;
            }
            for (int j = 0; j < n; j++, wx++) {
                unsigned long v;
                if (indexed) {
                    v = vc.check_pixel(wx, wy);
                } else if (s[3] == 255) {
                    v = vc.rgb_pixel(s[0], s[1], s[2], wx, wy);
                } else {
                    int bg = ViewColors::check_grey(vc.check_light(wx, wy)) * (255 - s[3]);
                    int a = s[3];
                    v = vc.rgb_pixel((s[0] * a + bg + 127) / 255, (s[1] * a + bg + 127) / 255,
                                     (s[2] * a + bg + 127) / 255, wx, wy);
                }
                store(row, wx, v, bpp, swap, msb);
            }
        }
        prev_py = py;
        prev_wy = wy;
    }
}

} /* namespace ttrp */
