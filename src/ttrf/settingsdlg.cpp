/*
 * ttrf's Settings dialog (settingsdlg.h).
 */
#include "settingsdlg.h"
#include "app.h"

#include "../../th/motif.h"
#include "../../th/th.h"
#include "../../tx/scale.h"
#include "../../tx/ttr.h"
#include "core/scale.h"

#include <stdio.h>
#include <string.h>
#include <X11/keysym.h>
#include <Xm/Form.h>
#include <Xm/Label.h>
#include <Xm/PushB.h>
#include <Xm/RowColumn.h>
#include <Xm/Scale.h>
#include <Xm/ToggleB.h>
#include <Xm/Xm.h>

namespace ttrf {

namespace {

enum { P_GAME, P_KEYS_ONE, P_KEYS_VERSUS, P_LOOK, P_COUNT };

struct KeyRef {
    SettingsDialog* dialog;
    int set, action, slot;
};

/* One per key button, for the callbacks (the dialog lives as long as the
 * program). */
KeyRef g_refs[KS_COUNT][A_COUNT][KEY_SLOTS];

struct DefaultsRef {
    SettingsDialog* dialog;
    int first, count;
};
DefaultsRef g_defaults[2];

Widget scale_row(Widget parent, const char* label, int lo, int hi, int value, const char* note)
{
    Widget r = tx::row(parent, label);
    Widget s = XtVaCreateManagedWidget("scale", xmScaleWidgetClass, r,
                                       XmNorientation, XmHORIZONTAL, XmNminimum, lo,
                                       XmNmaximum, hi, XmNvalue, value, XmNshowValue, True,
                                       XmNscaleWidth, ttr::scaled(220), (char*)0);
    tx::note(r, note);
    return s;
}

Widget toggle(Widget parent, const char* label, bool on)
{
    XmString l = XmStringCreateLocalized((char*)label);
    Widget t = XtVaCreateManagedWidget("toggle", xmToggleButtonWidgetClass, parent,
                                       XmNlabelString, l, XmNset, on ? True : False, (char*)0);
    XmStringFree(l);
    return t;
}

void set_label(Widget w, const char* s)
{
    XmString x = XmStringCreateLocalized((char*)(s && *s ? s : "-"));
    XtVaSetValues(w, XmNlabelString, x, (char*)0);
    XmStringFree(x);
}

int scale_value(Widget w)
{
    int v = 0;
    XmScaleGetValue(w, &v);
    return v;
}

} /* namespace */

SettingsDialog::SettingsDialog(App* app)
    : app_(app), das_(0), arr_(0), sdf_(0), ghost_(0), style_(0), effects_(0), renderer_(0),
      scale_(0), theme_(0), cap_set_(-1), cap_action_(-1), cap_slot_(-1)
{
    memset(keys_, 0, sizeof(keys_));
}

void SettingsDialog::show(Widget parent)
{
    /* Made anew each time, from the settings as they are. */
    pages_.destroy();
    cap_set_ = -1;
    work_ = app_->prefs();
    const Prefs& p = work_;
    static const char* const names[P_COUNT] = { "Game", "Keys: one player", "Keys: versus",
                                                "Appearance" };
    pages_.create(parent, "settingsDialog", "Settings", names, P_COUNT);

    Widget f = tx::frame(pages_.page(P_GAME), "Handling");
    das_ = scale_row(f, "Repeat after:", 0, 400, p.handling.das,
                     "ms a sideways key is held before it repeats");
    arr_ = scale_row(f, "Repeat every:", 0, 150, p.handling.arr, "ms; 0: straight to the wall");
    sdf_ = scale_row(f, "Soft drop:", 1, SDF_INSTANT, p.handling.sdf,
                     "times as fast as falling; 41: at once");
    f = tx::frame(pages_.page(P_GAME), "Help");
    ghost_ = toggle(f, "Show where the piece will land", p.ghost);

    keys_page(pages_.page(P_KEYS_ONE), KS_SINGLE, 1);
    keys_page(pages_.page(P_KEYS_VERSUS), KS_P1, 2);

    Widget pg = pages_.page(P_LOOK);
    f = tx::frame(pg, "Game");
    Widget r = tx::row(f, "Style:");
    const char* styles[ST_COUNT];
    int i;
    for (i = 0; i < ST_COUNT; i++)
        styles[i] = style_label(i);
    style_ = tx::drop_down(r, "style", styles, ST_COUNT, ST_COUNT, 16);
    tx::choose(style_, p.style);
    effects_ = toggle(f, "Effects: flashes, sparks, shaking", p.effects);
    r = tx::row(f, "Drawing:");
    const char* rs[R_COUNT];
    for (i = 0; i < R_COUNT; i++)
        rs[i] = renderer_label(i);
    renderer_ = tx::drop_down(r, "renderer", rs, R_COUNT, R_COUNT, 12);
    tx::choose(renderer_, p.renderer);
    tx::note(r, "automatic: OpenGL where the hardware draws it");

    f = tx::frame(pg, "Menus and dialogs");
    r = tx::row(f, "UI scale:");
    scale_ = tx::scale_drop_down(r, p.ui_scale.c_str());
    tx::note(r, "next start");
    themes_.clear();
    th::list_themes(&themes_);
    const char** items = new const char*[themes_.count() + 1];
    items[0] = "Same as ttr";
    for (i = 0; i < themes_.count(); i++)
        items[i + 1] = themes_[i].name;
    r = tx::row(f, "UI theme:");
    theme_ = tx::drop_down(r, "theme", items, themes_.count() + 1, 12, 18);
    delete [] items;
    tx::choose(theme_, 0);
    for (i = 0; i < themes_.count(); i++)
        if (th::compare_names(themes_[i].name, p.ui_theme.c_str()) == 0)
            tx::choose(theme_, i + 1);

    pages_.finish("Saved in ~/.config/ttrf/settings",
                  tx::PagedDialog::OK | tx::PagedDialog::APPLY | tx::PagedDialog::CANCEL,
                  pressed_cb, this);
    XtManageChild(pages_.dialog());
}

void SettingsDialog::keys_page(Widget page, int first, int sets)
{
    Widget box = page;
    if (sets > 1) {
        box = XtVaCreateManagedWidget("sets", xmRowColumnWidgetClass, page,
                                      XmNorientation, XmHORIZONTAL, XmNspacing, ttr::scaled(10),
                                      (char*)0);
    }
    for (int s = first; s < first + sets; s++) {
        Widget f = tx::frame(box, key_set_label(s));
        for (int a = 0; a < A_COUNT; a++) {
            Widget r = tx::row(f, action_label(a));
            for (int k = 0; k < KEY_SLOTS; k++) {
                Widget b = XtVaCreateManagedWidget("key", xmPushButtonWidgetClass, r,
                                                   XmNwidth, ttr::scaled(110),
                                                   XmNrecomputeSize, False, (char*)0);
                keys_[s][a][k] = b;
                KeyRef& ref = g_refs[s][a][k];
                ref.dialog = this;
                ref.set = s;
                ref.action = a;
                ref.slot = k;
                XtAddCallback(b, XmNactivateCallback, key_button_cb, (XtPointer)&ref);
                XtAddEventHandler(b, KeyPressMask, False, key_event_cb, (XtPointer)&ref);
                label_key(s, a, k);
            }
        }
    }
    DefaultsRef& d = g_defaults[first == KS_SINGLE ? 0 : 1];
    d.dialog = this;
    d.first = first;
    d.count = sets;
    XmString l = XmStringCreateLocalized((char*)"Default Keys");
    /* In a row of its own, so that it keeps its own width. */
    Widget bar = XtVaCreateManagedWidget("buttons", xmRowColumnWidgetClass, page,
                                         XmNorientation, XmHORIZONTAL, (char*)0);
    Widget b = XtVaCreateManagedWidget("defaults", xmPushButtonWidgetClass, bar,
                                       XmNlabelString, l, (char*)0);
    XmStringFree(l);
    XtAddCallback(b, XmNactivateCallback, defaults_cb, (XtPointer)&d);
    tx::note(page, "Click a key, then press the key you want; Escape keeps it, "
                   "Backspace clears it.");
}

void SettingsDialog::label_key(int set, int action, int slot)
{
    Widget b = keys_[set][action][slot];
    if (!b)
        return;
    ttr::Str l = key_label(work_.keys[set][action][slot]);
    set_label(b, l.c_str());
}

void SettingsDialog::capture(int set, int action, int slot)
{
    if (cap_set_ >= 0) {
        captured(NoSymbol, true, false);
    }
    cap_set_ = set;
    cap_action_ = action;
    cap_slot_ = slot;
    Widget b = keys_[set][action][slot];
    set_label(b, "Press a key");
    XtGrabKeyboard(b, True, GrabModeAsync, GrabModeAsync, CurrentTime);
}

void SettingsDialog::captured(KeySym k, bool cancel, bool clear)
{
    if (cap_set_ < 0)
        return;
    int s = cap_set_, a = cap_action_, slot = cap_slot_;
    Widget b = keys_[s][a][slot];
    XtUngrabKeyboard(b, CurrentTime);
    cap_set_ = -1;
    if (clear) {
        work_.keys[s][a][slot] = NoSymbol;
    } else if (!cancel && k != NoSymbol) {
        /* A key does one thing in a set: taken from where it was. */
        for (int aa = 0; aa < A_COUNT; aa++)
            for (int kk = 0; kk < KEY_SLOTS; kk++)
                if (work_.keys[s][aa][kk] == k && !(aa == a && kk == slot)) {
                    work_.keys[s][aa][kk] = NoSymbol;
                    label_key(s, aa, kk);
                }
        work_.keys[s][a][slot] = k;
    }
    label_key(s, a, slot);
}

void SettingsDialog::key_button_cb(Widget, XtPointer data, XtPointer)
{
    KeyRef* r = (KeyRef*)data;
    r->dialog->capture(r->set, r->action, r->slot);
}

void SettingsDialog::key_event_cb(Widget, XtPointer data, XEvent* ev, Boolean* go_on)
{
    KeyRef* r = (KeyRef*)data;
    SettingsDialog* d = r->dialog;
    if (d->cap_set_ < 0 || ev->type != KeyPress)
        return;
    XKeyEvent* k = &ev->xkey;
    KeySym ks = XLookupKeysym(k, 0);
    KeySym k1 = XLookupKeysym(k, 1);
    /* The keypad by its digits, whatever Num Lock says. */
    if (k1 >= XK_KP_0 && k1 <= XK_KP_9)
        ks = k1;
    if (ks >= XK_A && ks <= XK_Z)
        ks = ks - XK_A + XK_a;
    *go_on = False;
    if (ks == XK_Escape)
        d->captured(NoSymbol, true, false);
    else if (ks == XK_BackSpace || ks == XK_Delete)
        d->captured(NoSymbol, false, true);
    else
        d->captured(ks, false, false);
}

void SettingsDialog::defaults_cb(Widget, XtPointer data, XtPointer)
{
    DefaultsRef* r = (DefaultsRef*)data;
    SettingsDialog* d = r->dialog;
    if (d->cap_set_ >= 0)
        d->captured(NoSymbol, true, false);
    for (int s = r->first; s < r->first + r->count; s++) {
        d->work_.default_keys(s);
        for (int a = 0; a < A_COUNT; a++)
            for (int k = 0; k < KEY_SLOTS; k++)
                d->label_key(s, a, k);
    }
}

void SettingsDialog::pressed_cb(void* data, int which)
{
    ((SettingsDialog*)data)->pressed(which);
}

void SettingsDialog::pressed(int which)
{
    if (cap_set_ >= 0)
        captured(NoSymbol, true, false);
    if (which == tx::PagedDialog::CANCEL) {
        XtUnmanageChild(pages_.dialog());
        return;
    }
    Prefs& p = app_->prefs();
    int i;
    p.handling.das = scale_value(das_);
    p.handling.arr = scale_value(arr_);
    p.handling.sdf = scale_value(sdf_);
    p.ghost = XmToggleButtonGetState(ghost_) != False;
    p.effects = XmToggleButtonGetState(effects_) != False;
    int st = tx::chosen(style_);
    p.style = st >= 0 && st < ST_COUNT ? st : ST_CLASSIC;
    int rr = tx::chosen(renderer_);
    rr = rr >= 0 && rr < R_COUNT ? rr : R_AUTO;
    bool new_renderer = rr != p.renderer;
    p.renderer = rr;
    p.ui_scale = tx::scale_drop_down_value(scale_);
    for (int s = 0; s < KS_COUNT; s++)
        for (int a = 0; a < A_COUNT; a++)
            for (int k = 0; k < KEY_SLOTS; k++)
                p.keys[s][a][k] = work_.keys[s][a][k];
    int tm = tx::chosen(theme_);
    ttr::Str theme = tm >= 1 && tm <= themes_.count() ? themes_[tm - 1].name : "";
    bool new_theme = strcmp(theme.c_str(), p.ui_theme.c_str()) != 0;
    p.ui_theme = theme;
    if (new_theme) {
        th::Theme t;
        th::find_theme(theme.empty() ? tx::ttr_theme() : theme.c_str(), &t);
        Widget top = app_->shell();
        XrmDatabase db = XtDatabase(XtDisplay(top));
        th::apply_theme(&db, t);
        th::recolor(top, t, 0);
    }
    (void)i;
    p.save();
    app_->prefs_changed(new_renderer);
    if (which == tx::PagedDialog::OK)
        XtUnmanageChild(pages_.dialog());
}

} /* namespace ttrf */
