/*
 * Drawing a picture into a window (ttrp/DESIGN.md section 8): a view's
 * geometry (zoom and position) and the rendering of any rectangle of it
 * into a frame the size of the window. Zooms of 1 and more are whole
 * numbers and always the nearest pixel, so pixels stay sharp; below 1
 * they are 1/2, 1/3 and on, also nearest. Indexed pictures go through
 * their indices, never through RGB.
 */
#ifndef TTRP_RENDER_H
#define TTRP_RENDER_H

#include "core.h"

#include "../../tw/ximage.h"

namespace ttrp {

class Picture;
class ViewColors;
struct Grid;

/* a / b rounded down, b > 0. */
inline int floor_div(int a, int b)
{
    return a >= 0 ? a / b : -((-a + b - 1) / b);
}

struct ViewGeom {
    Rect area;          /* in the window */
    int num, den;       /* window pixels a picture pixel: num / den (one of them 1) */
    int ox, oy;         /* where picture pixel 0, 0 is, from the area's top left */
    ViewGeom() : num(1), den(1), ox(0), oy(0) {}

    int to_pic_x(int wx) const { return floor_div((wx - area.x - ox) * den, num); }
    int to_pic_y(int wy) const { return floor_div((wy - area.y - oy) * den, num); }
    int to_win_x(int px) const { return area.x + ox + floor_div(px * num, den); }
    int to_win_y(int py) const { return area.y + oy + floor_div(py * num, den); }
    /* The window pixels showing picture rectangle r, in the area. */
    Rect to_win(const Rect& r) const;
    /* The picture pixels window rectangle r shows (some partly). */
    Rect to_pic(const Rect& r) const;
    /* "4:1", "1:2". */
    void zoom_name(char* buf) const;
};

/* r (window pixels, clipped to g's area and the frame) of picture p as
 * g shows it, into frame. grid: its lines are drawn too (0: none). */
void render(const Picture& p, const ViewColors& vc, const ViewGeom& g, Rect r,
            const Grid* grid, tw::ClientImage* frame);

/* Window pixel x, y of the frame to p (bounds-checked). */
void put_pixel(tw::ClientImage* frame, int x, int y, unsigned long p);
/* Window pixel x, y of the frame (0 outside it). */
unsigned long get_pixel(const tw::ClientImage* frame, int x, int y);
/* A rectangle of the frame filled with p (clipped to it). */
void fill_frame(tw::ClientImage* frame, const Rect& r, unsigned long p);

} /* namespace ttrp */

#endif
