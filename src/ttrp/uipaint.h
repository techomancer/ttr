/*
 * Drawing the painted UI (ttrp/DESIGN.md section 1): rectangles, text in
 * the built-in font, icons, bevels and colours, in UI pixels of u x u
 * window pixels, into the canvas's frame, clipped to the part being
 * drawn. A part below full strength (the fade) is drawn into scratch
 * memory and mixed over the picture once, so overlapping primitives do
 * not mix twice. Ui and the palette editor draw with it.
 */
#ifndef TTRP_UIPAINT_H
#define TTRP_UIPAINT_H

#include "core.h"

namespace tw {
class ClientImage;
}

namespace ttrp {

class ViewColors;

/* Width of s in the built-in font, in UI pixels. */
int ui_text_w(const char* s);

class UiPaint {
public:
    explicit UiPaint(ViewColors& vc);
    virtual ~UiPaint() {}

    int scale() const { return u_; }

protected:
    /* One part: frame, the part's rectangle, the window area to draw and
     * the strength (of 16). False if nothing of it is to be drawn; else
     * draw, then end_part(). */
    bool begin_part(tw::ClientImage* frame, const Rect& part, const Rect& wr, int level);
    void end_part();
    /* Whether r touches what is being drawn. */
    bool visible(const Rect& r) const;

    unsigned long ov(int o) const;
    void fill(const Rect& r, unsigned long p);
    void px(int x, int y, unsigned long p);
    void text(int x, int y, const char* s, unsigned long p);
    void icon(int x, int y, int id, unsigned long p);
    /* A 7 x 7 picture: rows of '#' and '.'. */
    void mini(const char* const* b, int x, int y, unsigned long p);
    void bevel(const Rect& r, bool sunk);
    void outline(const Rect& r, unsigned long p);
    /* Any colour, over the checkerboard by its alpha (dithered where the
     * window cannot show it exactly). */
    void fill_rgba(const Rect& r, const unsigned char* rgba);

    ViewColors& vc_;
    int u_;
    bool bevels_;               /* the scheme bevels (else outlines) */
    tw::ClientImage* frame_;
    Rect clip_;
    int draw_level_;

private:
    UiPaint(const UiPaint&);
    UiPaint& operator=(const UiPaint&);
};

} /* namespace ttrp */

#endif
