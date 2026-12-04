/*
 * ttrv's pixels: tw::PixelFormat (tw/pixelformat.h), taking ti's images.
 */
#ifndef TTRV_PIXELS_H
#define TTRV_PIXELS_H

#include "../../ti/ti.h"
#include "../../tw/pixelformat.h"

namespace ttrv {

class PixelFormat : public tw::PixelFormat {
public:
    /* im (RGBA; alpha blended over bg, 0xRRGGBB) into out at dx, dy,
     * clipped to it. */
    void convert(const ti::Image& im, unsigned long bg, tw::ClientImage* out, int dx,
                 int dy) const
    {
        if (!im.empty())
            tw::PixelFormat::convert(im.row(0), im.w * 4, im.w, im.h, bg, out, dx, dy);
    }
};

} /* namespace ttrv */

#endif
