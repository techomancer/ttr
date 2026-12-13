/*
 * ttrf's Xlib painter (paint.h): a pixmap the size of the window, drawn
 * and copied up once a frame. On TrueColor the pixels are computed; on
 * PseudoColor (the Indy's 8 bits) each colour is allocated once, and
 * when the colormap is full the nearest one it has is taken.
 */
#include "paint.h"

#include <stdlib.h>
#include <string.h>

namespace ttrf {

namespace {

int shift_of(unsigned long mask)
{
    int s = 0;
    if (!mask)
        return 0;
    while (!(mask & 1)) {
        mask >>= 1;
        s++;
    }
    return s;
}

int bits_of(unsigned long mask)
{
    int n = 0;
    while (mask) {
        n += (int)(mask & 1);
        mask >>= 1;
    }
    return n;
}

} /* namespace */

XPainter::XPainter()
    : dpy_(0), win_(0), vis_(0), depth_(0), cmap_(0), gc_(0), back_(0), bw_(0), bh_(0), w_(0),
      h_(0), true_color_(false), rshift_(0), gshift_(0), bshift_(0), rbits_(0), gbits_(0),
      bbits_(0), backdrop_(0), cache_n_(0), map_(0), map_n_(0), cur_px_(0), cur_set_(false),
      cur_w_(-1), damage_n_(0)
{
}

XPainter::~XPainter()
{
    if (back_)
        XFreePixmap(dpy_, back_);
    if (gc_)
        XFreeGC(dpy_, gc_);
    delete [] map_;
}

bool XPainter::init(Display* dpy, Window win, Visual* vis, int depth, Colormap cmap)
{
    dpy_ = dpy;
    win_ = win;
    vis_ = vis;
    depth_ = depth;
    cmap_ = cmap;
    true_color_ = vis->c_class == TrueColor || vis->c_class == DirectColor;
    if (true_color_) {
        rshift_ = shift_of(vis->red_mask);
        gshift_ = shift_of(vis->green_mask);
        bshift_ = shift_of(vis->blue_mask);
        rbits_ = bits_of(vis->red_mask);
        gbits_ = bits_of(vis->green_mask);
        bbits_ = bits_of(vis->blue_mask);
    }
    XGCValues gv;
    gv.graphics_exposures = False;
    gc_ = XCreateGC(dpy, win, GCGraphicsExposures, &gv);
    return gc_ != 0;
}

const char* XPainter::name() const
{
    return true_color_ ? "X11" : "X11, 8-bit colormap";
}

unsigned long XPainter::pixel(unsigned rgb)
{
    unsigned r = (rgb >> 16) & 255, g = (rgb >> 8) & 255, b = rgb & 255;
    if (true_color_)
        return ((unsigned long)(r >> (8 - rbits_)) << rshift_) |
               ((unsigned long)(g >> (8 - gbits_)) << gshift_) |
               ((unsigned long)(b >> (8 - bbits_)) << bshift_);
    int i;
    for (i = 0; i < cache_n_; i++)
        if (cache_rgb_[i] == rgb)
            return cache_px_[i];
    unsigned long px = 0;
    XColor c;
    c.red = (unsigned short)(r * 257);
    c.green = (unsigned short)(g * 257);
    c.blue = (unsigned short)(b * 257);
    c.flags = DoRed | DoGreen | DoBlue;
    if (cache_n_ < CACHE && XAllocColor(dpy_, cmap_, &c)) {
        px = c.pixel;
    } else {
        /* Full: the nearest colour the map has. */
        if (!map_) {
            map_n_ = vis_->map_entries > 0 ? vis_->map_entries : 256;
            if (map_n_ > 4096)
                map_n_ = 4096;
            map_ = new XColor[map_n_];
            for (i = 0; i < map_n_; i++)
                map_[i].pixel = (unsigned long)i;
            XQueryColors(dpy_, cmap_, map_, map_n_);
        }
        long best = -1;
        for (i = 0; i < map_n_; i++) {
            long dr = (long)(map_[i].red >> 8) - (long)r;
            long dg = (long)(map_[i].green >> 8) - (long)g;
            long db = (long)(map_[i].blue >> 8) - (long)b;
            long d = dr * dr * 3 + dg * dg * 4 + db * db * 2;
            if (best < 0 || d < best) {
                best = d;
                px = map_[i].pixel;
            }
        }
    }
    if (cache_n_ < CACHE) {
        cache_rgb_[cache_n_] = rgb;
        cache_px_[cache_n_] = px;
        cache_n_++;
    } else {
        /* Overwrite at random: the cache stays a cache. */
        int k = rand() % CACHE;
        cache_rgb_[k] = rgb;
        cache_px_[k] = px;
    }
    return px;
}

void XPainter::use(unsigned rgb)
{
    unsigned long px = pixel(rgb);
    if (!cur_set_ || px != cur_px_) {
        XSetForeground(dpy_, gc_, px);
        cur_px_ = px;
        cur_set_ = true;
    }
}

void XPainter::width(int w)
{
    if (w != cur_w_) {
        XSetLineAttributes(dpy_, gc_, (unsigned)(w > 1 ? w : 0), LineSolid, CapRound, JoinRound);
        cur_w_ = w;
    }
}

void XPainter::begin(int w, int h)
{
    w_ = w > 0 ? w : 1;
    h_ = h > 0 ? h : 1;
    if (!back_ || bw_ != w_ || bh_ != h_) {
        if (back_)
            XFreePixmap(dpy_, back_);
        back_ = XCreatePixmap(dpy_, win_, (unsigned)w_, (unsigned)h_, (unsigned)depth_);
        bw_ = w_;
        bh_ = h_;
    }
}

void XPainter::end()
{
    if (damage_n_ > DAMAGE) {
        XCopyArea(dpy_, back_, win_, gc_, 0, 0, (unsigned)w_, (unsigned)h_, 0, 0);
    } else {
        for (int i = 0; i < damage_n_; i++) {
            const XRectangle& r = damage_[i];
            XCopyArea(dpy_, back_, win_, gc_, r.x, r.y, r.width, r.height, r.x, r.y);
        }
    }
    damage_n_ = 0;
    /* Wait for the server: a slow one (an Indy) otherwise gets frames
     * queued faster than it draws them, and everything else waits. */
    XSync(dpy_, False);
}

void XPainter::clip(int x, int y, int w, int h)
{
    XRectangle r;
    r.x = (short)x;
    r.y = (short)y;
    r.width = (unsigned short)(w > 0 ? w : 0);
    r.height = (unsigned short)(h > 0 ? h : 0);
    XSetClipRectangles(dpy_, gc_, 0, 0, &r, 1, Unsorted);
}

void XPainter::unclip()
{
    XSetClipMask(dpy_, gc_, None);
}

void XPainter::damage(int x, int y, int w, int h)
{
    if (x < 0) {
        w += x;
        x = 0;
    }
    if (y < 0) {
        h += y;
        y = 0;
    }
    if (x + w > w_)
        w = w_ - x;
    if (y + h > h_)
        h = h_ - y;
    if (w <= 0 || h <= 0 || damage_n_ > DAMAGE)
        return;
    if (damage_n_ == DAMAGE) {
        damage_n_ = DAMAGE + 1;
        return;
    }
    XRectangle& r = damage_[damage_n_++];
    r.x = (short)x;
    r.y = (short)y;
    r.width = (unsigned short)w;
    r.height = (unsigned short)h;
}

void XPainter::damage_all()
{
    damage_n_ = DAMAGE + 1;
}

void XPainter::fill(int x, int y, int w, int h, unsigned rgb)
{
    if (w <= 0 || h <= 0)
        return;
    use(rgb);
    XFillRectangle(dpy_, back_, gc_, x, y, (unsigned)w, (unsigned)h);
}

void XPainter::fill_alpha(int x, int y, int w, int h, unsigned rgb, int alpha)
{
    if (alpha <= 8)
        return;
    /* Few steps on a colormap, so a fade does not take it over. */
    if (!true_color_)
        alpha = (alpha + 32) / 64 * 64;
    fill(x, y, w, h, mix(backdrop_, rgb, alpha > 255 ? 255 : alpha));
}

void XPainter::gradient(int x, int y, int w, int h, unsigned top, unsigned bottom)
{
    if (true_color_ && h > 1) {
        /* Bands of a few rows: cheap, and smooth enough. */
        int band = h / 16 > 1 ? h / 16 : 1;
        for (int yy = 0; yy < h; yy += band) {
            int t = yy * 255 / h;
            fill(x, y + yy, w, band < h - yy ? band : h - yy, mix(top, bottom, t));
        }
        return;
    }
    fill(x, y, w, h, mix(top, bottom, 128));
}

void XPainter::polygon(const int* xy, int n, unsigned rgb)
{
    XPoint pts[16];
    if (n > 16)
        n = 16;
    for (int i = 0; i < n; i++) {
        pts[i].x = (short)xy[2 * i];
        pts[i].y = (short)xy[2 * i + 1];
    }
    use(rgb);
    XFillPolygon(dpy_, back_, gc_, pts, n, Convex, CoordModeOrigin);
}

void XPainter::line(int x1, int y1, int x2, int y2, unsigned rgb, int w)
{
    use(rgb);
    width(w);
    XDrawLine(dpy_, back_, gc_, x1, y1, x2, y2);
}

void XPainter::glow_line(int x1, int y1, int x2, int y2, unsigned rgb, int w)
{
    line(x1, y1, x2, y2, mix(backdrop_, rgb, 90), w + 2 + w / 2);
    line(x1, y1, x2, y2, lighter(rgb, 60), w);
}

} /* namespace ttrf */
