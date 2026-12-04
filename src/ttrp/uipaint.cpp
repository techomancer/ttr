/* Drawing the painted UI (uipaint.h). */
#include "uipaint.h"
#include "render.h"
#include "uifont.h"
#include "uiicons.h"
#include "xcolors.h"

#include "../../tw/ximage.h"

#include <stdlib.h>
#include <string.h>

namespace ttrp {

namespace {

Rect isect(const Rect& a, const Rect& b)
{
    Rect r = a;
    r.clip(b);
    return r;
}

/* Scratch for drawing below full level: the UI's pixels of the clip
 * rectangle and whether each is drawn. */
struct Scratch {
    unsigned long* px;
    unsigned char* on;
    int size;
    Scratch() : px(0), on(0), size(0) {}
    bool want(int n)
    {
        if (n <= size)
            return true;
        unsigned long* p = (unsigned long*)realloc(px, sizeof(unsigned long) * (size_t)n);
        if (!p)
            return false;
        px = p;
        unsigned char* o = (unsigned char*)realloc(on, (size_t)n);
        if (!o)
            return false;
        on = o;
        size = n;
        return true;
    }
};
Scratch g_scratch;

} /* namespace */

int ui_text_w(const char* s)
{
    return s ? (int)strlen(s) * k_ui_font_w : 0;
}

UiPaint::UiPaint(ViewColors& vc)
    : vc_(vc), u_(1), bevels_(true), frame_(0), draw_level_(16)
{
}

bool UiPaint::begin_part(tw::ClientImage* frame, const Rect& part, const Rect& wr, int level)
{
    frame_ = frame;
    clip_ = isect(part, wr);
    clip_.clip(Rect(0, 0, frame->width(), frame->height()));
    draw_level_ = level;
    if (clip_.empty() || level <= 0)
        return false;
    if (level < 16) {
        if (!g_scratch.want(clip_.w * clip_.h))
            return false;
        memset(g_scratch.on, 0, (size_t)(clip_.w * clip_.h));
    }
    return true;
}

void UiPaint::end_part()
{
    if (draw_level_ < 16) {
        for (int y = clip_.y; y < clip_.y + clip_.h; y++) {
            int base = (y - clip_.y) * clip_.w - clip_.x;
            for (int x = clip_.x; x < clip_.x + clip_.w; x++)
                if (g_scratch.on[base + x])
                    put_pixel(frame_, x, y,
                              vc_.mix(get_pixel(frame_, x, y), g_scratch.px[base + x],
                                      draw_level_, x, y));
        }
    }
    draw_level_ = 16;
}

bool UiPaint::visible(const Rect& r) const
{
    return !isect(r, clip_).empty();
}

unsigned long UiPaint::ov(int o) const
{
    return vc_.overlay(o);
}

void UiPaint::fill(const Rect& r0, unsigned long p)
{
    Rect r = isect(r0, clip_);
    if (r.empty())
        return;
    if (draw_level_ >= 16) {
        fill_frame(frame_, r, p);
        return;
    }
    for (int y = r.y; y < r.y + r.h; y++) {
        int base = (y - clip_.y) * clip_.w - clip_.x;
        for (int x = r.x; x < r.x + r.w; x++) {
            g_scratch.px[base + x] = p;
            g_scratch.on[base + x] = 1;
        }
    }
}

void UiPaint::px(int x, int y, unsigned long p)
{
    if (!clip_.contains(x, y))
        return;
    if (draw_level_ >= 16) {
        put_pixel(frame_, x, y, p);
        return;
    }
    int i = (y - clip_.y) * clip_.w + x - clip_.x;
    g_scratch.px[i] = p;
    g_scratch.on[i] = 1;
}

void UiPaint::text(int x, int y, const char* s, unsigned long p)
{
    if (!s)
        return;
    int w = ui_text_w(s) * u_;
    if (isect(Rect(x, y, w, k_ui_font_h * u_), clip_).empty())
        return;
    for (; *s; s++, x += k_ui_font_w * u_) {
        int c = (unsigned char)*s;
        if (c < 32 || c > 126)
            c = '?';
        const unsigned char* g = k_ui_font[c - 32];
        for (int row = 0; row < k_ui_font_h; row++) {
            unsigned char bits = g[row];
            if (!bits)
                continue;
            for (int col = 0; col < k_ui_font_w; col++)
                if (bits & (0x80 >> col))
                    fill(Rect(x + col * u_, y + row * u_, u_, u_), p);
        }
    }
}

void UiPaint::icon(int x, int y, int id, unsigned long p)
{
    if (id < 0 || id >= UI_ICON_COUNT)
        return;
    for (int row = 0; row < k_ui_icon_h; row++) {
        const char* r = k_ui_icons[id][row];
        for (int col = 0; col < k_ui_icon_w && r[col]; col++)
            if (r[col] == '#')
                fill(Rect(x + col * u_, y + row * u_, u_, u_), p);
    }
}

void UiPaint::mini(const char* const* b, int x, int y, unsigned long p)
{
    for (int row = 0; row < 7; row++)
        for (int col = 0; col < 7; col++)
            if (b[row][col] == '#')
                fill(Rect(x + col * u_, y + row * u_, u_, u_), p);
}

void UiPaint::outline(const Rect& r, unsigned long p)
{
    fill(Rect(r.x, r.y, r.w, u_), p);
    fill(Rect(r.x, r.y + r.h - u_, r.w, u_), p);
    fill(Rect(r.x, r.y, u_, r.h), p);
    fill(Rect(r.x + r.w - u_, r.y, u_, r.h), p);
}

void UiPaint::bevel(const Rect& r, bool sunk)
{
    if (!bevels_) {
        outline(r, ov(OV_UI_INK));
        return;
    }
    unsigned long hi = ov(sunk ? OV_UI_DARK : OV_UI_LIGHT);
    unsigned long lo = ov(sunk ? OV_UI_LIGHT : OV_UI_DARK);
    fill(Rect(r.x, r.y, r.w, u_), hi);
    fill(Rect(r.x, r.y, u_, r.h), hi);
    fill(Rect(r.x + u_, r.y + r.h - u_, r.w - u_, u_), lo);
    fill(Rect(r.x + r.w - u_, r.y + u_, u_, r.h - u_), lo);
}

void UiPaint::fill_rgba(const Rect& r0, const unsigned char* c)
{
    Rect r = isect(r0, clip_);
    if (r.empty())
        return;
    if (c[3] == 255 && vc_.exact_rgb()) {
        fill(r, vc_.any_pixel(c[0], c[1], c[2], 0, 0));
        return;
    }
    int a = c[3];
    for (int y = r.y; y < r.y + r.h; y++)
        for (int x = r.x; x < r.x + r.w; x++) {
            int g = ViewColors::check_grey(vc_.check_light(x, y)) * (255 - a);
            px(x, y,
               vc_.any_pixel((c[0] * a + g + 127) / 255, (c[1] * a + g + 127) / 255,
                             (c[2] * a + g + 127) / 255, x, y));
        }
}

} /* namespace ttrp */
