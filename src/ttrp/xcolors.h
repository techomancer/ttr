/*
 * The picture's colours on the screen (ttrp/DESIGN.md section 8): the
 * visual ttrp's canvases use, and pixels for palette entries, RGB
 * colours and the overlays (the checkerboard, the area outside the
 * picture, grid lines, frames).
 *
 * - Colour index (CI): a PseudoColor visual, 12 or 8 bits deep, with a
 *   colormap of ttrp's own, every entry writable. In an indexed picture
 *   entry i is palette entry i, exactly; in 12 bits the overlays have a
 *   bank of their own (3840 on), in 8 bits they take entries the palette
 *   does not use, else the nearest ones. RGB pictures are dithered to a
 *   colour cube (16 levels in 12 bits, 6 in 8).
 * - TrueColor: tables of pixels, made from the palette.
 */
#ifndef TTRP_XCOLORS_H
#define TTRP_XCOLORS_H

#include "core.h"

#include <X11/Xlib.h>

namespace ttrp {

struct Colors;

enum Overlay {
    OV_OUTSIDE,         /* around the picture */
    OV_CHECK_LIGHT,     /* the checkerboard behind clear pixels */
    OV_CHECK_DARK,
    OV_FRAME,           /* the magnifier's frame, the divider */
    OV_GRID,            /* grid lines */
    OV_BLACK,
    OV_WHITE,
    /* The painted UI's colours (ui.h), set by its colour scheme. */
    OV_UI_FACE,
    OV_UI_LIGHT,
    OV_UI_DARK,
    OV_UI_INK,
    OV_UI_DIM,          /* items that cannot be used now */
    OV_UI_ACC,          /* the highlight: the tool in use, the menu item under the pointer */
    OV_UI_ACC_INK,
    OV_COUNT
};

class ViewColors {
public:
    ViewColors();
    ~ViewColors();

    /* The visual: "auto" (CI for indexed pictures, TrueColor for RGB
     * ones, where the screen has both), "ci", "truecolor" or "default"
     * (the screen's default visual, with a colormap of its own if it is
     * PseudoColor). rgb: the first picture is RGB. False if the screen
     * has nothing ttrp can draw in. */
    bool init(Display* dpy, int screen, const char* choice, bool rgb);

    Visual* visual() const { return visual_; }
    int depth() const { return depth_; }
    Colormap colormap() const { return cmap_; }
    bool ci() const { return ci_; }
    /* "12-bit CI", "24-bit TrueColor". */
    const char* name() const { return name_; }

    /* The picture's mode and palette: the colormap (CI) or the tables. */
    void set_colors(Mode m, const Colors& c);
    /* An indexed picture's palette entries only, as colour cycling shows
     * them (after set_colors with the same palette's size): CI stores
     * them in the colormap, TrueColor changes its table, and the frame
     * must then be drawn again. */
    void show_entries(const Colors& c);

    unsigned long index_pixel(int i) const { return index_[i & 255]; }
    unsigned long overlay(int o) const { return overlay_[o]; }
    /* An RGB colour at window position x, y (CI: dithered). */
    unsigned long rgb_pixel(int r, int g, int b, int x, int y) const
    {
        if (!ci_)
            return chan_[0][r] | chan_[1][g] | chan_[2][b];
        return cube_pixel(r, g, b, x, y);
    }
    /* Any colour at window position x, y, for the palette editor:
     * exact in TrueColor, dithered to the RGB cube in CI, or to a small
     * cube of its own beside an indexed picture's palette in 12-bit CI,
     * or else the palette's nearest entry. */
    unsigned long any_pixel(int r, int g, int b, int x, int y) const
    {
        if (!ci_)
            return chan_[0][r] | chan_[1][g] | chan_[2][b];
        if (levels_)
            return cube_pixel(r, g, b, x, y);
        if (pick_levels_) {
            const unsigned char* d = dither_[((y & 3) << 2) | (x & 3)];
            return (unsigned long)pick_base_ +
                   ((unsigned long)d[r] * (unsigned long)pick_levels_ + d[g]) *
                       (unsigned long)pick_levels_ +
                   d[b];
        }
        return nearest_pixel(r, g, b);
    }
    /* any_pixel is exact, needing no dither. */
    bool exact_rgb() const { return !ci_; }
    /* The checkerboard's pixel and colour at window position x, y. */
    bool check_light(int x, int y) const { return ((x >> 3) ^ (y >> 3)) & 1; }
    unsigned long check_pixel(int x, int y) const
    {
        return overlay_[check_light(x, y) ? OV_CHECK_LIGHT : OV_CHECK_DARK];
    }
    static int check_grey(bool light) { return light ? 0xcc : 0x99; }

    /* over shown over under at 'level' of 16 at window x, y: blended
     * (TrueColor), or a screen door (CI: whether the 4 x 4 ordered
     * threshold there is below the level). */
    unsigned long mix(unsigned long under, unsigned long over, int level, int x, int y) const;

private:
    ViewColors(const ViewColors&);
    ViewColors& operator=(const ViewColors&);

    unsigned long cube_pixel(int r, int g, int b, int x, int y) const
    {
        const unsigned char* d = dither_[((y & 3) << 2) | (x & 3)];
        return ((unsigned long)d[r] * (unsigned long)levels_ + d[g]) * (unsigned long)levels_ +
               d[b];
    }
    unsigned long true_pixel(unsigned long rgb) const;
    unsigned long nearest_pixel(int r, int g, int b) const;

    Display* dpy_;
    Visual* visual_;
    int depth_;
    Colormap cmap_;
    bool own_cmap_;
    bool ci_;
    int entries_;           /* CI: the colormap's size */
    char name_[40];
    Mode mode_;
    int levels_;            /* CI RGB: the cube's levels a channel (0: indexed) */
    unsigned long chan_[3][256];    /* TrueColor: each channel's value as pixel bits */
    int chan_shift_[3];             /* TrueColor: each channel's lowest bit */
    unsigned long index_[256];
    unsigned long overlay_[OV_COUNT];
    /* CI RGB: a channel's level for each of the 16 dither thresholds
     * (of the pick cube's levels beside an indexed picture). */
    unsigned char dither_[16][256];
    int pick_levels_;               /* CI indexed: the pick cube's levels (0: none) */
    int pick_base_;                 /* its first entry */
    /* CI indexed without a pick cube: the palette, and the nearest entry
     * of each 4-bit-a-channel colour as found (-1: not yet). */
    unsigned char pal_[256][3];
    int pal_n_;
    mutable short near_[4096];
};

/* The overlays' colours, 0xRRGGBB; set_overlay_rgb changes one (then
 * ViewColors::set_colors again). */
unsigned long overlay_rgb(int o);
void set_overlay_rgb(int o, unsigned long rgb);

} /* namespace ttrp */

#endif
