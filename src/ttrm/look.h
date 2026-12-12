/*
 * src/ttrm/look.h - what Options > Settings sets for every ttrm window
 * (ttrm/DESIGN.md section 15): the font and its rendering, the text
 * colour scheme, the colours of the differences, the UI scale and theme.
 * Also what the windows draw the same way: the difference colours and the
 * buttons of the strips between the panes.
 */
#ifndef TTRM_LOOK_H
#define TTRM_LOOK_H

#include "../../tg/editsource.h"
#include "../../th/scheme.h"
#include "../core/str.h"

#include <Xm/Xm.h>

namespace ttrm {

struct Look {
    ttr::Str font;              /* chosen; "": automatic */
    ttr::Str auto_font;         /* the automatic one, at the UI scale */
    ttr::Str text_rendering;    /* auto, sharp, smooth */
    ttr::Str scheme;            /* the text's colour scheme */
    ttr::Str diff_colors;       /* one of k_diff_themes' names */
    ttr::Str ui_scale;          /* "": ttr's */
    ttr::Str ui_theme;          /* "": ttr's */

    const char* grid_font() const { return font.empty() ? auto_font.c_str() : font.c_str(); }
};

/* The one Look, filled by main() from the settings. */
Look& look();

/* The dialog, over parent's window; one at a time. On OK or Apply every
 * window is told (Win::look_changed) and the settings are saved. */
void settings_dialog(Widget parent);

/* The colours of the differences. Each theme has tones for light and
 * for dark colour schemes; the bars are the strong colours of the
 * overview bar and the strips. */
struct BarColors {
    th::Color changed, added, removed, conflict;
};
enum { k_diff_theme_count = 4 };
extern const char* const k_diff_themes[k_diff_theme_count];
/* The panes' colours for a colour scheme, in the chosen difference
 * colours. */
void pane_colors(const th::Scheme& scheme, tg::EditColors* c, tg::DiffColors* d);
BarColors bar_colors();

/* The width of the overview bar, and of a strip for a cell height, at
 * the UI scale. */
int overview_width();
int strip_width(int cell_h);

/* A strip's button: a raised square with an arrow pointing right or
 * left, or the cross of a delete. Lit while the pointer is on it. */
enum { SB_RIGHT, SB_LEFT, SB_DELETE };
struct StripPixels {
    unsigned long face, lit, light, dark, glyph, del;
    void init(Widget w);    /* from w's colours */
};
/* The size of a strip's buttons for a cell height. */
int strip_button_size(int cell_h);
void draw_strip_button(Display* dpy, Drawable d, GC gc, const StripPixels& px, int x, int y,
                       int size, int glyph, bool lit);

/* A new window no bigger than the screen: what its panes ask for (their
 * columns times a big font) can be wider. Before it is realized. */
void fit_screen(Widget shell);

} /* namespace ttrm */

#endif
