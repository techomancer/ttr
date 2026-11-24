/*
 * tx/pixmap.cpp - RGB pixels on any visual (tx/pixmap.h).
 */
#include "pixmap.h"

#include <X11/Xutil.h>

#include <stdlib.h>

namespace tx {

namespace {

/* The shift that puts an 8 bit channel under 'mask', and its width. */
void channel(unsigned long mask, int* shift, int* bits)
{
    *shift = 0;
    *bits = 0;
    if (!mask)
        return;
    while (!(mask & 1)) {
        mask >>= 1;
        (*shift)++;
    }
    while (mask & 1) {
        mask >>= 1;
        (*bits)++;
    }
}

/* The colours allocated so far on a colormap visual: icons have few. */
struct Allocated {
    uint32_t rgb;
    unsigned long pixel;
};
enum { MAX_ALLOCATED = 256 };
Allocated g_alloc[MAX_ALLOCATED];
int g_nalloc = 0;

/* The colormap cell nearest to rgb, for a colormap that is full. */
unsigned long nearest(Display* dpy, Screen* scr, uint32_t rgb)
{
    Visual* vis = DefaultVisualOfScreen(scr);
    int n = vis->map_entries;
    if (n <= 0 || n > 4096)
        return BlackPixelOfScreen(scr);
    XColor* cells = (XColor*)malloc(sizeof(XColor) * (size_t)n);
    if (!cells)
        return BlackPixelOfScreen(scr);
    for (int i = 0; i < n; i++)
        cells[i].pixel = (unsigned long)i;
    XQueryColors(dpy, DefaultColormapOfScreen(scr), cells, n);
    long r = (long)((rgb >> 16) & 0xff), g = (long)((rgb >> 8) & 0xff), b = (long)(rgb & 0xff);
    long best = -1;
    unsigned long pixel = 0;
    for (int i = 0; i < n; i++) {
        long dr = (cells[i].red >> 8) - r, dg = (cells[i].green >> 8) - g,
             db = (cells[i].blue >> 8) - b;
        long d = 3 * dr * dr + 4 * dg * dg + 2 * db * db;
        if (best < 0 || d < best) {
            best = d;
            pixel = cells[i].pixel;
        }
    }
    free(cells);
    return pixel;
}

} /* namespace */

unsigned long rgb_pixel(Display* dpy, Screen* scr, uint32_t rgb)
{
    Visual* vis = DefaultVisualOfScreen(scr);
    rgb &= 0xffffff;
    if (vis->c_class == TrueColor || vis->c_class == DirectColor) {
        int rs, rb, gs, gb, bs, bb;
        channel(vis->red_mask, &rs, &rb);
        channel(vis->green_mask, &gs, &gb);
        channel(vis->blue_mask, &bs, &bb);
        unsigned long r = (rgb >> 16) & 0xff, g = (rgb >> 8) & 0xff, b = rgb & 0xff;
        return ((r >> (8 - rb)) << rs) | ((g >> (8 - gb)) << gs) | ((b >> (8 - bb)) << bs);
    }
    for (int i = 0; i < g_nalloc; i++)
        if (g_alloc[i].rgb == rgb)
            return g_alloc[i].pixel;
    XColor c;
    c.red = (unsigned short)(((rgb >> 16) & 0xff) * 257);
    c.green = (unsigned short)(((rgb >> 8) & 0xff) * 257);
    c.blue = (unsigned short)((rgb & 0xff) * 257);
    c.flags = DoRed | DoGreen | DoBlue;
    unsigned long p;
    if (g_nalloc < MAX_ALLOCATED && XAllocColor(dpy, DefaultColormapOfScreen(scr), &c))
        p = c.pixel;
    else
        p = nearest(dpy, scr, rgb);
    if (g_nalloc < MAX_ALLOCATED) {
        g_alloc[g_nalloc].rgb = rgb;
        g_alloc[g_nalloc].pixel = p;
        g_nalloc++;
    }
    return p;
}

Pixmap rgb_pixmap(Display* dpy, Screen* scr, const uint32_t* rgb, int width, int height)
{
    Visual* vis = DefaultVisualOfScreen(scr);
    int depth = DefaultDepthOfScreen(scr);
    XImage* img = XCreateImage(dpy, vis, (unsigned)depth, ZPixmap, 0, 0, (unsigned)width,
                               (unsigned)height, 32, 0);
    if (!img)
        return None;
    img->data = (char*)malloc((size_t)img->bytes_per_line * height);
    if (!img->data) {
        XDestroyImage(img);
        return None;
    }
    /* Runs of one colour are common: look each up once. */
    uint32_t last = 0xff000000u;
    unsigned long pixel = 0;
    for (int y = 0; y < height; y++)
        for (int x = 0; x < width; x++) {
            uint32_t p = rgb[y * width + x] & 0xffffff;
            if (p != last) {
                pixel = rgb_pixel(dpy, scr, p);
                last = p;
            }
            XPutPixel(img, x, y, pixel);
        }
    Pixmap pm = XCreatePixmap(dpy, RootWindowOfScreen(scr), (unsigned)width, (unsigned)height,
                              (unsigned)depth);
    GC gc = XCreateGC(dpy, pm, 0, 0);
    XPutImage(dpy, pm, gc, img, 0, 0, 0, 0, (unsigned)width, (unsigned)height);
    XFreeGC(dpy, gc);
    XDestroyImage(img);
    return pm;
}

uint32_t pixel_rgb(Display* dpy, Screen* scr, unsigned long pixel)
{
    XColor c;
    c.pixel = pixel;
    XQueryColor(dpy, DefaultColormapOfScreen(scr), &c);
    return ((uint32_t)(c.red >> 8) << 16) | ((uint32_t)(c.green >> 8) << 8) | (c.blue >> 8);
}

} /* namespace tx */
