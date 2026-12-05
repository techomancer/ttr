/* A dock pane (uipane.h). */
#include "uipane.h"
#include "ui.h"
#include "xcolors.h"

namespace ttrp {

namespace {

const char* const k_cross[7] = { ".......", ".#...#.", "..#.#..", "...#...", "..#.#..",
                                 ".#...#.", "......." };

} /* namespace */

UiPane::UiPane(ViewColors& vc, UiHost* host) : UiPaint(vc), host_(host)
{
}

void UiPane::damage()
{
    host_->ui_damage(r_);
}

Rect UiPane::close_box() const
{
    return Rect(r_.x + (k_pane_w - 11) * u_, r_.y + u_, 9 * u_, 9 * u_);
}

void UiPane::draw_head(const char* title)
{
    fill(r_, ov(OV_UI_FACE));
    fill(Rect(r_.x, r_.y, u_, r_.h), ov(OV_UI_DARK));
    fill(Rect(r_.x + r_.w - u_, r_.y, u_, r_.h), ov(OV_UI_DARK));
    unsigned long ink = ov(OV_UI_INK);
    text(r_.x + 3 * u_, r_.y + u_, title, ink);
    Rect cb = close_box();
    draw_button(cb, 0, false, false);
    mini(k_cross, cb.x + u_, cb.y + u_, ink);
    fill(Rect(r_.x, r_.y + k_pane_head_h * u_, r_.w, u_), ov(OV_UI_DARK));
}

void UiPane::draw_button(const Rect& r, const char* label, bool on, bool dim)
{
    if (!visible(r))
        return;
    fill(r, ov(on ? OV_UI_ACC : OV_UI_FACE));
    bevel(r, on);
    if (label)
        text(r.x + (r.w - ui_text_w(label) * u_) / 2, r.y + u_, label,
             ov(on ? OV_UI_ACC_INK : dim ? OV_UI_DIM : OV_UI_INK));
}

} /* namespace ttrp */
