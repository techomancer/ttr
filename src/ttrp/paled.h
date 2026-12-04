/*
 * The palette editor (ttrp/DESIGN.md section 1, milestone 5), painted
 * like the rest of the UI and in the picture's window, so a CI window
 * shows the entries exactly and edits are seen at once:
 *   - the panel (p, or a double click on a swatch): every entry, RGB or
 *     HSV sliders with alpha, a saturation/value field with a hue strip,
 *     #hex and decimal fields, ramps (gradients) over a range of entries,
 *     copy, swap, the ranges (cycling's and Shade's: set from the
 *     entries selected, their speed and direction), and Reset, Cancel,
 *     OK;
 *   - the picker (a middle click on a swatch, or on FG or BG): the field,
 *     hue and alpha, and #hex, for that one colour.
 * The palette is edited live (UiHost::pal_preview); OK makes the edits
 * one undo step (pal_commit), Cancel puts the palette back.
 */
#ifndef TTRP_PALED_H
#define TTRP_PALED_H

#include "picture.h"
#include "uipaint.h"

#include <X11/Xlib.h>

namespace ttrp {

class UiHost;

class PalEditor : public UiPaint {
public:
    PalEditor(ViewColors& vc, UiHost* host);

    void set_style(int u, bool bevels);
    void resize(int w, int h);

    /* The panel on entry i of c (mode: the picture's). */
    void open_panel(Mode m, const Colors& c, int i);
    /* The picker at window x, y: on entry i of c, or (i < 0) on FG or BG's
     * colour rgba (RGB pictures, whose FG and BG are colours). */
    void open_picker(Mode m, const Colors& c, int i, bool fg, const unsigned char* rgba, int x,
                     int y);
    bool open() const { return kind_ != K_NONE; }
    /* Closed as by OK or Cancel. */
    void finish(bool ok);
    /* Closed with no more ado (the palette changed under it: undo, another
     * picture). */
    void drop();
    void refresh()
    {
        if (open())
            damage();
    }

    bool covers(int wx, int wy) const;
    /* An event: true if the editor took it. */
    bool input(XEvent* ev);
    void draw(tw::ClientImage* frame, const Rect& wr);

private:
    enum Kind { K_NONE, K_PANEL, K_PICKER };
    enum Drag { D_NONE, D_MOVE, D_SLIDER, D_FIELD, D_HUE, D_ALPHA, D_SPEED };
    enum Button { B_RGB, B_HSV, B_RAMP, B_HSV_RAMP, B_COPY, B_SWAP, B_SET_RANGE, B_UNSET, B_OFF,
                  B_BACK, B_FWD, B_CYCLE, B_RESET, B_CANCEL, B_OK, B_CLOSE, B_COUNT };

    Rect box() const;
    Rect title() const;
    Rect close_box() const;
    Rect cell(int i) const;
    Rect slider(int k) const;
    Rect speed() const;
    Rect field() const;
    Rect hue() const;
    Rect alpha() const;
    Rect old_new() const;
    Rect text_box(int f) const;
    Rect button(int b) const;
    const char* button_label(int b) const;

    unsigned char* cur();
    void load_hsv();
    void set_rgba(const unsigned char* c, bool keep_hsv);
    void set_hsv(double h, double s, double v);
    void changed();
    void damage();
    void press_at(int x, int y, int b, unsigned state, Time t);
    void drag_to(int x, int y);
    void slider_to(int k, int x);
    void do_button(int b);
    void ramp(bool hsv);
    /* The range the edited entry is in (-1: none). */
    int range() const { return work_.range_of(cur_); }
    void set_range();
    void speed_to(int x);
    void apply_text();
    bool key(XEvent* ev);

    void draw_panel();
    void draw_picker();
    void draw_cell(int i);
    void draw_slider(int k);
    void draw_speed();
    void draw_field();
    void draw_strip(const Rect& r, bool is_hue);
    void draw_text_box(int f);
    void draw_button(int b);

    UiHost* host_;
    Kind kind_;
    Mode mode_;
    Colors orig_, work_;
    int cur_, lo_, hi_;         /* the entry edited; the range */
    bool colour_;               /* the picker is on FG or BG's colour, not an entry */
    bool fg_;
    unsigned char col_[4], orig_col_[4];
    double h_, s_, v_;          /* the colour as HSV, 0 to 1 */
    bool hsv_;                  /* the sliders are H, S, V (else R, G, B) */
    int x_, y_;                 /* the box's top left, window pixels */
    int panel_x_, panel_y_;     /* where the panel was last (-1: not yet) */
    int W_, H_;
    Drag drag_;
    int drag_k_, grab_x_, grab_y_;
    int focus_;                 /* the text field typed in: 0 hex, 1 decimal, -1 none */
    char buf_[32];
    bool pressed_;
};

} /* namespace ttrp */

#endif
