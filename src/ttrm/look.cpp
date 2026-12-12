/*
 * src/ttrm/look.cpp - Options > Settings, the difference colours and the
 * strips' buttons (look.h).
 */
#include "look.h"
#include "app.h"
#include "ui.h"

#include "../../th/motif.h"
#include "../../th/theme.h"
#include "../../tw/grid_widget.h"
#include "../../tx/fontchooser.h"
#include "../../tx/pages.h"
#include "../../tx/scale.h"
#include "../../tx/ttr.h"
#include "../core/scale.h"
#include "../core/settings.h"

#include <stdio.h>
#include <string.h>
#include <Xm/ToggleB.h>

namespace ttrm {

const char* const k_diff_themes[k_diff_theme_count] = { "Soft", "Vivid", "Classic",
                                                        "High contrast" };

namespace {

Look g_look;

/* A theme: the panes' tones on light and on dark schemes, and the bars. */
struct DiffTheme {
    tg::DiffColors light, dark;
    BarColors bars;
};

tg::DiffColors diff(th::Color changed, th::Color changed_text, th::Color added,
                    th::Color removed, th::Color filler, th::Color ignored, th::Color conflict,
                    th::Color current)
{
    tg::DiffColors d;
    d.changed = changed;
    d.changed_text = changed_text;
    d.added = added;
    d.removed = removed;
    d.filler = filler;
    d.ignored_text = ignored;
    d.conflict = conflict;
    d.current = current;
    return d;
}

const DiffTheme& theme_of(const char* name)
{
    static DiffTheme t[k_diff_theme_count];
    static bool made = false;
    if (!made) {
        made = true;
        /* Soft: pale tones, blue for a change (ttrm's first colours). */
        t[0].light = diff(0xdde8f8, 0xa8c4f0, 0xd4f2cc, 0xf6d4d4, 0xe2e2e2, 0xa0a0a0, 0xffd8a8,
                          0xe08000);
        t[0].dark = diff(0x23324a, 0x3d5a8a, 0x1f3d23, 0x4a2323, 0x303030, 0x707070, 0x5a3a14,
                         0xe08000);
        t[0].bars.changed = 0x5a86cc;
        t[0].bars.added = 0x4ca64c;
        t[0].bars.removed = 0xcc4c4c;
        t[0].bars.conflict = 0xd2601e;
        /* Vivid: the same hues, stronger. */
        t[1].light = diff(0xc4d8fc, 0x86acf2, 0xb4e8a6, 0xf4b8b8, 0xd6d6d6, 0x949494, 0xffc27a,
                          0xff7000);
        t[1].dark = diff(0x1e3a6a, 0x3a68b8, 0x1c5224, 0x6a2428, 0x383838, 0x7c7c7c, 0x744610,
                         0xff8c00);
        t[1].bars.changed = 0x3a72d8;
        t[1].bars.added = 0x2c9e38;
        t[1].bars.removed = 0xd83838;
        t[1].bars.conflict = 0xe86c14;
        /* Classic: yellow for a change, as the old diff tools had it. */
        t[2].light = diff(0xfff2b0, 0xf0d050, 0xd8f4d0, 0xf8d2d2, 0xe4e4e4, 0xa0a0a0, 0xffc8a0,
                          0xd04000);
        t[2].dark = diff(0x4a4218, 0x7e6c1c, 0x1f3d23, 0x4a2323, 0x303030, 0x707070, 0x5a3a14,
                         0xe08000);
        t[2].bars.changed = 0xd0aa00;
        t[2].bars.added = 0x4ca64c;
        t[2].bars.removed = 0xcc4c4c;
        t[2].bars.conflict = 0xd2601e;
        /* High contrast: saturated, for a dim screen or tired eyes. */
        t[3].light = diff(0xaaccff, 0x5c94f0, 0x94e690, 0xffa4a4, 0xc8c8c8, 0x707070, 0xffac50,
                          0xff0000);
        t[3].dark = diff(0x00387c, 0x2a6ad8, 0x005c1c, 0x880000, 0x444444, 0x9a9a9a, 0x8a4c00,
                         0xffa000);
        t[3].bars.changed = 0x0050e0;
        t[3].bars.added = 0x00a000;
        t[3].bars.removed = 0xe00000;
        t[3].bars.conflict = 0xff7800;
    }
    for (int i = 0; i < k_diff_theme_count; i++)
        if (name && th::compare_names(name, k_diff_themes[i]) == 0)
            return t[i];
    return t[0];
}

/* ---- the dialog ---- */

const char* const k_texts[3] = { "auto", "sharp", "smooth" };
const char* const k_text_labels[3] = { "Automatic", "Sharp", "Smooth" };

struct Dialog {
    tx::PagedDialog pages;
    tx::FontChooser* font;
    Widget scale, text, scheme, diff, theme;
    th::List schemes, themes;
    Dialog() : font(0), scale(0), text(0), scheme(0), diff(0), theme(0) {}
};
Dialog* g_dialog;

void put(ttr::SettingsFile* f, const char* name, const char* value, const char* dflt)
{
    if (strcmp(value, dflt) == 0)
        f->remove(name);
    else
        f->set(name, value);
}

void save()
{
    static const char* const header[] = {
        "# ttrm's settings, written by ttrm. Each line is name: value, as an",
        "# X resource of class TTRm would be.", 0
    };
    ttr::SettingsFile f;
    ttr::Str path = settings_path();
    f.load(path.c_str());
    f.set_header(header);
    put(&f, "font", g_look.font.c_str(), "");
    put(&f, "textRendering", g_look.text_rendering.c_str(), "auto");
    put(&f, "colorScheme", g_look.scheme.c_str(), "Light");
    put(&f, "diffColors", g_look.diff_colors.c_str(), k_diff_themes[0]);
    put(&f, "uiScale", g_look.ui_scale.c_str(), "");
    put(&f, "uiTheme", g_look.ui_theme.c_str(), "");
    f.save(path.c_str());
}

void pressed(void*, int which)
{
    Dialog& d = *g_dialog;
    if (which == tx::PagedDialog::CANCEL) {
        XtUnmanageChild(d.pages.dialog());
        return;
    }
    Look& l = g_look;
    l.ui_scale = tx::scale_drop_down_value(d.scale);
    l.font = d.font->get();
    int t = tx::chosen(d.text);
    l.text_rendering = k_texts[t >= 0 && t < 3 ? t : 0];
    int s = tx::chosen(d.scheme);
    if (s >= 0 && s < d.schemes.count())
        l.scheme = d.schemes[s].name;
    int c = tx::chosen(d.diff);
    l.diff_colors = k_diff_themes[c >= 0 && c < k_diff_theme_count ? c : 0];
    int tm = tx::chosen(d.theme);
    ttr::Str theme = tm >= 1 && tm <= d.themes.count() ? d.themes[tm - 1].name : "";
    bool new_theme = strcmp(theme.c_str(), l.ui_theme.c_str()) != 0;
    l.ui_theme = theme;
    if (new_theme) {
        /* Widgets change colour in place; dialogs made later get the
         * theme through the resource database. */
        th::Theme th_;
        th::find_theme(theme.empty() ? tx::ttr_theme() : theme.c_str(), &th_);
        Widget top = d.pages.dialog();
        while (XtParent(top))
            top = XtParent(top);
        XrmDatabase db = XtDatabase(XtDisplay(top));
        th::apply_theme(&db, th_);
        for (int i = 0; i < Win::count(); i++)
            th::recolor(Win::at(i)->shell(), th_, twGridWidgetClass);
    }
    for (int i = 0; i < Win::count(); i++)
        Win::at(i)->look_changed();
    save();
    if (which == tx::PagedDialog::OK)
        XtUnmanageChild(d.pages.dialog());
}

} /* namespace */

Look& look()
{
    return g_look;
}

void settings_dialog(Widget parent)
{
    using tx::frame;
    using tx::note;
    using tx::row;
    if (!g_dialog)
        g_dialog = new Dialog;
    Dialog& d = *g_dialog;
    /* Made anew each time, from the current values, over the window that
     * asked (the one before may be closed by now). */
    d.pages.destroy();
    delete d.font;
    d.font = 0;
    while (XtParent(parent))
        parent = XtParent(parent);
    static const char* const names[1] = { "Appearance" };
    d.pages.create(parent, "settingsDialog", "Settings", names, 1);
    Widget pg = d.pages.page(0);

    Widget f = frame(pg, "Size");
    Widget r = row(f, "UI scale:");
    d.scale = tx::scale_drop_down(r, g_look.ui_scale.c_str());
    note(r, "menus, dialogs, bars, the automatic font (next start)");

    f = frame(pg, "Text");
    r = row(f, "Font:");
    d.font = new tx::FontChooser(r, "font", tx::FontChooser::FIXED | tx::FontChooser::UNICODE |
                                                tx::FontChooser::AUTOMATIC);
    d.font->set_automatic_preview(g_look.auto_font.c_str());
    r = row(f, "Rendering:");
    d.text = tx::drop_down(r, "text", k_text_labels, 3, 3, 12);
    note(r, "smooth needs OpenGL; automatic: smooth from 18 pixels");

    f = frame(pg, "Colors");
    d.schemes.clear();
    th::list_schemes(&d.schemes);
    d.themes.clear();
    th::list_themes(&d.themes);
    int i;
    int nn = d.schemes.count() > d.themes.count() + 1 ? d.schemes.count() : d.themes.count() + 1;
    const char** items = new const char*[nn + 1];
    for (i = 0; i < d.schemes.count(); i++)
        items[i] = d.schemes[i].name;
    r = row(f, "Color scheme:");
    d.scheme = tx::drop_down(r, "scheme", items, d.schemes.count(),
                             d.schemes.count() < 12 ? d.schemes.count() : 12, 18);
    note(r, "the text; shared with ttrcode and ttrt");
    r = row(f, "Differences:");
    d.diff = tx::drop_down(r, "diff", k_diff_themes, k_diff_theme_count, k_diff_theme_count, 18);
    note(r, "changed, added and removed lines");
    items[0] = "Same as ttr";
    for (i = 0; i < d.themes.count(); i++)
        items[i + 1] = d.themes[i].name;
    r = row(f, "UI theme:");
    d.theme = tx::drop_down(r, "theme", items, d.themes.count() + 1, 12, 18);
    note(r, "menus and dialogs");
    delete [] items;

    d.pages.finish(0, tx::PagedDialog::OK | tx::PagedDialog::APPLY | tx::PagedDialog::CANCEL,
                   pressed, 0);

    d.font->set(g_look.font.c_str());
    int t = 0;
    for (i = 0; i < 3; i++)
        if (strcmp(g_look.text_rendering.c_str(), k_texts[i]) == 0)
            t = i;
    tx::choose(d.text, t);
    for (i = 0; i < d.schemes.count(); i++)
        if (th::compare_names(d.schemes[i].name, g_look.scheme.c_str()) == 0)
            tx::choose(d.scheme, i);
    int c = 0;
    for (i = 0; i < k_diff_theme_count; i++)
        if (th::compare_names(k_diff_themes[i], g_look.diff_colors.c_str()) == 0)
            c = i;
    tx::choose(d.diff, c);
    tx::choose(d.theme, 0);
    for (i = 0; i < d.themes.count(); i++)
        if (th::compare_names(d.themes[i].name, g_look.ui_theme.c_str()) == 0)
            tx::choose(d.theme, i + 1);
    XtManageChild(d.pages.dialog());
}

/* ---- colours ---- */

void pane_colors(const th::Scheme& scheme, tg::EditColors* out, tg::DiffColors* dout)
{
    tg::EditColors& c = *out;
    c.text = scheme.get(th::SC_FOREGROUND);
    c.background = scheme.get(th::SC_BACKGROUND);
    c.selected_text = scheme.get(th::SC_SELECTION_FG);
    c.selected_background = scheme.get(th::SC_SELECTION_BG);
    c.gutter_text = scheme.get(th::SC_GUTTER_FG);
    c.gutter_background = scheme.get(th::SC_GUTTER_BG);
    c.control = scheme.get(th::SC_CONTROL);
    c.found_background = scheme.get(th::SC_FIND_BG);
    c.cursor = scheme.get(th::SC_CURSOR);
    c.syntax[0] = c.text;
    c.syntax[te::SYN_COMMENT] = scheme.get(th::SC_COMMENT);
    c.syntax[te::SYN_KEYWORD] = scheme.get(th::SC_KEYWORD);
    c.syntax[te::SYN_TYPE] = scheme.get(th::SC_KEYWORD);
    c.syntax[te::SYN_STRING] = scheme.get(th::SC_STRING);
    c.syntax[te::SYN_NUMBER] = scheme.get(th::SC_NUMBER);
    c.syntax[te::SYN_PREPROC] = scheme.get(th::SC_PREPROCESSOR);
    c.current_line = scheme.get(th::SC_CURRENT_LINE);
    c.ruler = scheme.get(th::SC_RULER);
    c.whitespace = scheme.get(th::SC_WHITESPACE);
    const DiffTheme& t = theme_of(g_look.diff_colors.c_str());
    *dout = scheme.dark ? t.dark : t.light;
}

BarColors bar_colors()
{
    return theme_of(g_look.diff_colors.c_str()).bars;
}

/* ---- sizes and the strips' buttons ---- */

int overview_width()
{
    return ttr::scaled(14);
}

/* Two buttons and a little band between them; wider for a big font. */
int strip_width(int cell_h)
{
    int w = 2 * strip_button_size(cell_h) + ttr::scaled(18), least = ttr::scaled(46);
    return w > least ? w : least;
}

/* About a row high, so that a big font gets big buttons too. */
int strip_button_size(int cell_h)
{
    int lo = ttr::scaled(15), hi = ttr::scaled(32);
    int s = cell_h + 2;
    return s < lo ? lo : s > hi ? hi : s;
}

namespace {

unsigned long lighter(Widget w, Pixel p)
{
    XColor c;
    c.pixel = p;
    XQueryColor(XtDisplay(w), DefaultColormapOfScreen(XtScreen(w)), &c);
    th::Color rgb = ((th::Color)(c.red >> 8) << 16) | ((th::Color)(c.green >> 8) << 8) |
                    (th::Color)(c.blue >> 8);
    th::Color lit = 0;
    for (int sh = 0; sh <= 16; sh += 8) {
        unsigned v = (rgb >> sh) & 0xff;
        lit |= (th::Color)((v + 255) / 2) << sh;
    }
    return th::pixel(w, lit);
}

} /* namespace */

void StripPixels::init(Widget w)
{
    Pixel bg = 0, fg = 0, ts = 0, bs = 0;
    XtVaGetValues(w, XmNbackground, &bg, XmNforeground, &fg, XmNtopShadowColor, &ts,
                  XmNbottomShadowColor, &bs, (char*)0);
    face = bg;
    lit = lighter(w, bg);
    light = ts;
    dark = bs;
    glyph = fg;
    del = th::pixel(w, 0xc01818);
}

void draw_strip_button(Display* dpy, Drawable dr, GC gc, const StripPixels& px, int x, int y,
                       int size, int glyph, bool lit)
{
    int t = size >= 18 ? 2 : 1;     /* the bevel */
    XSetForeground(dpy, gc, lit ? px.lit : px.face);
    XFillRectangle(dpy, dr, gc, x, y, (unsigned)size, (unsigned)size);
    for (int i = 0; i < t; i++) {
        XSetForeground(dpy, gc, px.light);
        XDrawLine(dpy, dr, gc, x + i, y + i, x + size - 1 - i, y + i);
        XDrawLine(dpy, dr, gc, x + i, y + i, x + i, y + size - 1 - i);
        XSetForeground(dpy, gc, px.dark);
        XDrawLine(dpy, dr, gc, x + i, y + size - 1 - i, x + size - 1 - i, y + size - 1 - i);
        XDrawLine(dpy, dr, gc, x + size - 1 - i, y + i, x + size - 1 - i, y + size - 1 - i);
    }
    int in = size - 2 * t;              /* inside the bevel */
    int cx = x + size / 2, cy = y + size / 2;
    if (glyph == SB_DELETE) {
        int a = in / 2 - in / 5;
        XSetForeground(dpy, gc, px.del);
        XSetLineAttributes(dpy, gc, (unsigned)(size >= 18 ? 3 : 2), LineSolid, CapButt,
                           JoinMiter);
        XDrawLine(dpy, dr, gc, cx - a, cy - a, cx + a, cy + a);
        XDrawLine(dpy, dr, gc, cx - a, cy + a, cx + a, cy - a);
        XSetLineAttributes(dpy, gc, 1, LineSolid, CapButt, JoinMiter);
        return;
    }
    /* A triangle as high as two thirds of the inside. */
    int h = in / 3;
    if (h < 3)
        h = 3;
    int w = h;
    XPoint p[3];
    if (glyph == SB_RIGHT) {
        p[0].x = (short)(cx - w / 2);
        p[1].x = (short)(cx - w / 2);
        p[2].x = (short)(cx - w / 2 + w + 1);
    } else {
        p[0].x = (short)(cx + w / 2);
        p[1].x = (short)(cx + w / 2);
        p[2].x = (short)(cx + w / 2 - w - 1);
    }
    p[0].y = (short)(cy - h);
    p[1].y = (short)(cy + h);
    p[2].y = (short)cy;
    XSetForeground(dpy, gc, px.glyph);
    XFillPolygon(dpy, dr, gc, p, 3, Convex, CoordModeOrigin);
}

void fit_screen(Widget shell)
{
    WidgetList kids = 0;
    Cardinal n = 0;
    XtVaGetValues(shell, XmNchildren, &kids, XmNnumChildren, &n, (char*)0);
    if (n == 0)
        return;
    XtWidgetGeometry want;
    XtQueryGeometry(kids[0], 0, &want);
    Screen* scr = XtScreen(shell);
    /* Room for the window manager's frame and a taskbar. */
    int max_w = WidthOfScreen(scr) * 94 / 100, max_h = HeightOfScreen(scr) * 88 / 100;
    if (!(want.request_mode & CWWidth) || !(want.request_mode & CWHeight))
        return;
    if (want.width <= max_w && want.height <= max_h)
        return;
    /* Both, or the shell takes the one not set as nothing. */
    XtVaSetValues(shell, XmNwidth, (Dimension)(want.width < max_w ? want.width : max_w),
                  XmNheight, (Dimension)(want.height < max_h ? want.height : max_h), (char*)0);
}

} /* namespace ttrm */
