/*
 * The painted UI (ttrp/DESIGN.md section 1): the menu bar and its menus,
 * the toolbox (tools, built-in brushes, FG over BG, the palette) and the
 * status line, drawn by ttrp itself into the picture's window, in its
 * pixels, at a whole-number scale, in one of the colour schemes. It lies
 * over the picture and fades in and out: blended over a few frames in
 * TrueColor, dissolved with an ordered screen door in colour index
 * windows. The canvas calls draw() after the picture and its overlays.
 */
#ifndef TTRP_UI_H
#define TTRP_UI_H

#include "canvas.h"
#include "core.h"
#include "layerspane.h"
#include "paint.h"
#include "paled.h"
#include "spritepanes.h"
#include "uipaint.h"

#include "../core/str.h"

#include <Xm/Xm.h>

namespace ttrp {

struct Colors;
class Picture;
class ViewColors;

/* Menus: a table each. */
enum {
    MI_PUSH,
    MI_TOGGLE,
    MI_RADIO,
    MI_SEP,
    MI_SUB,         /* a submenu of the items up to MI_END */
    MI_END
};

struct MenuItem {
    int kind;
    const char* label;
    char mnemonic;
    const char* accel;
    int cmd;
};

struct UiMenu {
    const char* title;
    char mnemonic;
    const MenuItem* items;
};

/* A toolbox button: its icon (uiicons.h) and command. */
struct UiTool {
    int icon;
    int cmd;
};

/* The built-in brushes offered: shape, size. */
struct BuiltinBrush {
    int shape, size;
};
extern const BuiltinBrush k_builtin_brushes[];
extern const int k_nbuiltin_brushes;

class UiHost {
public:
    virtual ~UiHost() {}
    virtual void ui_command(int cmd) = 0;
    /* A toggle, radio item or tool button is on. */
    virtual bool ui_checked(int cmd) = 0;
    virtual bool ui_enabled(int cmd) = 0;
    /* A label to show instead of the table's (0: the table's). */
    virtual const char* ui_label(int cmd) = 0;
    /* Window pixels to draw again; then everything damaged to the screen. */
    virtual void ui_damage(const Rect& wr) = 0;
    virtual void ui_flush() = 0;
    /* Palette entry i clicked with button 1 or 3 (double: twice). */
    virtual void swatch_entry(int i, int button, bool double_click) = 0;
    /* A built-in brush clicked. */
    virtual void swatch_brush(int shape, int size) = 0;
    /* FG/BG clicked: swap them. */
    virtual void swatch_swap() = 0;
    /* The clear swatch clicked with button 1 (FG clear) or 3 (BG). */
    virtual void swatch_clear(int button) = 0;
    /* The palette editor: the palette as edited, shown at once (no undo
     * step); its edits kept, as one undo step from 'before' to the
     * palette now. */
    virtual void pal_preview(const Colors& c) = 0;
    virtual void pal_commit(const Colors& before) = 0;
    /* The picker on FG or BG of an RGB picture: the colour, at once. */
    virtual void colour_preview(bool fg, const unsigned char* rgba) = 0;
    /* Colour cycling on or off, and whether it is on. */
    virtual void pal_cycle() = 0;
    virtual bool pal_cycling() = 0;
    /* The Layers pane (layerspane.h): layer i made current; a property
     * of it set (commit: as an undo step, from what it was before any
     * previews; else shown at once, unrecorded); a layer moved to index
     * 'to'; renamed (the host asks for the name); a button pressed; the
     * pane closed. */
    virtual void layer_select(int i) = 0;
    virtual void layer_set(int i, int prop, int value, bool commit) = 0;
    virtual void layer_move(int from, int to) = 0;
    virtual void layer_rename(int i) = 0;
    virtual void layer_button(int b) = 0;
    virtual void layers_pane(bool on) = 0;
    /* The sprite panes (spritepanes.h): a cell clicked in the Sheet pane
     * (button 1 or 3); a pane closed (PANE_SHEET, PANE_PREVIEW). */
    virtual void sheet_cell(int col, int row, int button) = 0;
    virtual void sprite_pane(int pane, bool on) = 0;
};

/* The colour schemes. */
enum {
    SCHEME_STONE,
    SCHEME_CHARCOAL,
    SCHEME_INK,
    SCHEME_COUNT
};
const char* ui_scheme_name(int s);
/* By name (any case), or -1. */
int ui_scheme_by_name(const char* name);

class Ui : public CanvasOverlay, public UiPaint {
public:
    Ui(Widget timer_widget, ViewColors& vc, UiHost* host, const UiMenu* menus, int nmenus,
       const UiTool* tools, int ntools);
    ~Ui();

    /* Settings; each redraws what it changes. */
    void set_scale(int s);
    void set_left(bool left);
    bool left() const { return left_; }
    /* The scheme's colours into the overlays (then ViewColors::set_colors). */
    void set_scheme(int s);
    int scheme() const { return scheme_; }

    /* The window's size. */
    void resize(int w, int h);
    /* The window less the bars and the toolbox, where pictures are fitted. */
    Rect free_area() const;

    /* Shown or hidden; animate: fade (else at once). */
    void show(bool on, bool animate);
    bool shown() const { return target_ == 16; }

    void set_title(const char* s);
    void set_status(const char* s);
    /* What the swatches show. brush < 0: a cut brush. */
    void set_swatches(Mode m, const Colors* c, const Colour& fg, const Colour& bg, int brush);
    /* Checked and enabled states changed: draw the toolbox and menus again. */
    void changed();

    /* An event in the window: true if the UI took it. */
    bool input(XEvent* ev);
    /* The pointer at x, y is over the UI (shown, or a menu open). */
    bool covers(int wx, int wy) const;
    bool menu_open() const { return menu_ >= 0; }
    void close_menu();

    /* The palette editor on entry i (p, a double click on a swatch). */
    void open_palette(int i);
    /* Closed without a word (the palette changed under it). */
    void drop_palette() { pal_.drop(); }
    bool palette_open() const { return pal_.open(); }
    /* The editor drawn again (cycling went on or off). */
    void palette_damage() { pal_.refresh(); }

    /* The dock panes (uipane.h), in a column on the side away from the
     * toolbox: Layers on top, Sheet under it, Preview at the bottom; and
     * the page they show. */
    void show_pane(int pane, bool on);
    bool pane_shown(int pane) const { return pane_on_[pane]; }
    void show_layers(bool on) { show_pane(PANE_LAYERS, on); }
    bool layers_shown() const { return pane_on_[PANE_LAYERS]; }
    void set_picture(const Picture* p, SpriteView* s = 0);
    /* The sheet's pixels or the current cell changed: the Sheet pane
     * drawn again. */
    void sheet_changed();

    /* CanvasOverlay */
    void draw_over(tw::ClientImage* frame, const Rect& wr);

    /* The fade's timer (public for the C trampoline). */
    void tick();

private:
    Ui(const Ui&);
    Ui& operator=(const Ui&);

    /* Layout. */
    Rect bar() const;
    Rect status() const;
    Rect toolbox() const;
    Rect tool_rect(int i) const;
    Rect brush_rect(int i) const;
    /* The dock column, and each pane's place in it. */
    Rect dock_rect() const;
    Rect pane_rect(int pane) const;
    void place_panes();
    UiPane* pane(int i);
    Rect fgbg_rect() const;
    Rect clear_rect() const;
    void palette_geom(int* x, int* y, int* cw, int* ch, int* cols, int* n) const;
    Rect title_rect(int m) const;
    int title_x(int m) const;
    /* An open menu's items (submenus' items skipped) and rectangle. */
    int items(int m, const MenuItem** out, int max) const;
    int sub_items(const MenuItem* sub, const MenuItem** out, int max) const;
    Rect menu_rect(const MenuItem* const* it, int n, int x, int y) const;
    int item_at(const MenuItem* const* it, int n, const Rect& r, int wx, int wy) const;
    Rect sub_rect() const;

    /* Drawing. */
    void fill_colour(const Rect& r, const Colour* c, int entry);
    void draw_bar();
    void draw_status();
    void draw_toolbox();
    void draw_menu(const MenuItem* const* it, int n, const Rect& r, int hot);

    void damage_all();
    void damage_menus();
    void open_menu(int m);
    void activate(const MenuItem* it);
    bool menu_key(XEvent* ev);
    void middle_click(int x, int y);
    void timer(bool on);

    Widget tw_;
    UiHost* host_;
    const UiMenu* menus_;
    int nmenus_;
    const UiTool* tools_;
    int ntools_;
    bool left_;
    int scheme_;
    int W_, H_;
    int level_, target_;        /* of 16: 0 hidden, 16 shown */
    XtIntervalId timer_;
    ttr::Str title_, status_;
    Mode mode_;
    const Colors* colors_;
    Colour fg_, bg_;
    int brush_;
    /* Menus. */
    int menu_;                  /* the open menu, or -1 */
    int hot_;                   /* its item under the pointer or keys, or -1 */
    int sub_;                   /* the open submenu's MI_SUB item in menu_, or -1 */
    int sub_hot_;
    bool menu_pressed_;         /* the button that opened it is still down */
    bool moved_;                /* the pointer moved since */
    Rect drawn_menu_, drawn_sub_;
    /* Toolbox presses. */
    bool pressed_;
    Time last_click_;
    int last_entry_;
    PalEditor pal_;
    LayersPane layers_;
    SheetPane sheet_;
    PreviewPane preview_;
    bool pane_on_[PANE_COUNT];
    int pane_pressed_;          /* a press in that pane: its motion and release go there; -1 */
};

} /* namespace ttrp */

#endif
