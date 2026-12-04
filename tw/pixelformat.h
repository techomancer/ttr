/*
 * tw/pixelformat.h - RGBA pixels into a visual's pixel format (ttrv/DESIGN.md
 * section 5.1; moved here from ttrv for ttrp). TrueColor and DirectColor of any channel layout, 16, 24
 * or 32 bits a pixel, in the server's byte order; PseudoColor and
 * GrayScale (the 8-bit Indy) through a colour cube allocated read-only
 * in the colormap, ordered-dithered.
 */
#ifndef TW_PIXELFORMAT_H
#define TW_PIXELFORMAT_H

#include "ximage.h"

#include <X11/Xlib.h>

namespace tw {

class PixelFormat {
public:
    PixelFormat();
    ~PixelFormat();

    /* For windows of this visual and colormap. False if it is neither
     * kind (1-bit screens). */
    bool init(Display* dpy, Visual* visual, Colormap cmap, int depth);
    void release();
    /* Forget the colours allocated, leaving them allocated: for a
     * pixmap that outlives the connection (the wallpaper). */
    void keep() { ncube_ = 0; }

    /* 0xRRGGBB as a pixel. */
    unsigned long pixel(unsigned long rgb) const;
    /* w x h RGBA pixels (stride bytes a row; alpha blended over bg,
     * 0xRRGGBB) into out at dx, dy, clipped to it. out must be of this
     * visual and depth. */
    void convert(const unsigned char* rgba, int stride, int w, int h, unsigned long bg,
                 ClientImage* out, int dx, int dy) const;
    bool true_color() const { return true_color_; }
    /* TrueColor: where channel c (0 red, 1 green, 2 blue) sits. */
    int shift(int c) const { return shift_[c]; }
    int bits(int c) const { return bits_[c]; }

    /* Pixel p at x of an image row of bpp bits a pixel, swapped to the
     * server's order if it is not ours (ClientImage::swapped). */
    static void store(Display* dpy, char* row, int x, unsigned long p, int bpp, bool swap);

private:
    PixelFormat(const PixelFormat&);
    PixelFormat& operator=(const PixelFormat&);

    Display* dpy_;
    Colormap cmap_;
    bool true_color_;
    int shift_[3], bits_[3];        /* TrueColor: each channel's place */
    int levels_;                    /* the cube: levels_^3 colours */
    unsigned long* cube_;           /* the pixels, r * L * L + g * L + b */
    int ncube_;                     /* allocated (to free) */
};

} /* namespace tw */

#endif
