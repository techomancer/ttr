/*
 * tx/pixmap.h - RGB pixels as X pixels and pixmaps, on any visual: true
 * colour by the masks, a colormap (8 bit IRIX screens) by allocating
 * each colour once, or the nearest the colormap has when it is full.
 */
#ifndef TX_PIXMAP_H
#define TX_PIXMAP_H

#include "core/port.h"

#include <X11/Intrinsic.h>

namespace tx {

/* 0xRRGGBB as a pixel of the screen's default visual and colormap. */
unsigned long rgb_pixel(Display* dpy, Screen* scr, uint32_t rgb);

/* A pixmap of the screen's default depth from width x height 0xRRGGBB
 * pixels; None on failure. */
Pixmap rgb_pixmap(Display* dpy, Screen* scr, const uint32_t* rgb, int width, int height);

/* A pixel's colour as 0xRRGGBB, in the screen's default colormap. */
uint32_t pixel_rgb(Display* dpy, Screen* scr, unsigned long pixel);

} /* namespace tx */

#endif
