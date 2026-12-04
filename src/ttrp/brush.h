/*
 * Brushes (ttrp/DESIGN.md section 4.1): a small image in the picture's
 * mode with a handle. Built-in brushes are shapes only (their colour is
 * FG or BG when painting); cut brushes keep their pixels, and a pixel
 * that is clear (alpha 0) is never painted.
 */
#ifndef TTRP_BRUSH_H
#define TTRP_BRUSH_H

#include "core.h"

namespace ttrp {

class Picture;
class Layer;
class Mask;
struct Colors;

enum BrushShape {
    SHAPE_ROUND,
    SHAPE_SQUARE,
    SHAPE_DITHER        /* a square of every other pixel */
};

class Brush {
public:
    Brush();
    ~Brush();
    bool copy(const Brush& o);

    /* A built-in brush, size 1 to 32 pixels across. */
    bool builtin(int shape, int size, Mode m);
    /* Cut from the picture: what it shows (l == 0) or layer l, rectangle
     * r, only where sel is in (sel may be 0). False if r is empty. */
    bool cut(const Picture& p, const Layer* l, const Rect& r, const Mask* sel);
    /* A clear brush of w x h in mode m, to be drawn into with pixel(),
     * its handle in the middle (text). */
    bool blank(int w, int h, Mode m);
    unsigned char* pixel(int x, int y);
    /* The pixels in mode m and palette 'to', from palette 'from' (the
     * page the brush came from): indexed pixels take the nearest entry
     * of 'to' (pixels with alpha under 128 become clear), RGB ones the
     * entry's colour. False if out of memory. */
    bool convert(Mode m, const Colors& from, const Colors& to);
    /* The brush as a one-layer picture with palette c, for files and the
     * clipboard (Picture::flatten makes the file's pixels). */
    bool to_picture(Picture* out, const Colors& c) const;

    bool shape_only() const { return shape_; }
    int shape() const { return kind_; }
    int size() const { return size_; }
    Mode mode() const { return mode_; }
    int bpp() const { return mode_bpp(mode_); }
    int width() const { return w_; }
    int height() const { return h_; }
    int handle_x() const { return hx_; }
    int handle_y() const { return hy_; }
    void set_handle(int x, int y) { hx_ = x; hy_ = y; }
    /* The pixel at x, y (bpp bytes; alpha last), clear outside. */
    const unsigned char* at(int x, int y) const;
    bool covers(int x, int y) const { return at(x, y)[bpp() - 1] != 0; }

    /* Transforms (the Brush menu): the handle moves with the pixels. */
    void flip_x();
    void flip_y();
    bool rotate90();                    /* clockwise */
    bool rotate(double degrees);        /* nearest pixel */
    bool scale(int w, int h);           /* nearest pixel */
    bool halve() { return scale((w_ + 1) / 2, (h_ + 1) / 2); }
    bool twice() { return scale(w_ * 2, h_ * 2); }
    /* One pixel of px around the shape (4 neighbours), growing the
     * brush by one on each side (a built-in brush just grows: its
     * colour is chosen when painting); trim() takes the shape's edge
     * away. */
    bool outline(const unsigned char* px);
    void trim();

private:
    Brush(const Brush&);
    Brush& operator=(const Brush&);

    bool alloc(int w, int h, Mode m);

    Mode mode_;
    int w_, h_, hx_, hy_;
    unsigned char* px_;
    bool shape_;
    int kind_, size_;
};

} /* namespace ttrp */

#endif
