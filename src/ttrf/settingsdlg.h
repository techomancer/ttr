/*
 * ttrf's Settings dialog (ttrf/DESIGN.md section 6): handling, the
 * three sets of keys, and how it looks. Keys are set by clicking one and
 * pressing the key wanted; Escape leaves it, Backspace clears it.
 */
#ifndef TTRF_SETTINGSDLG_H
#define TTRF_SETTINGSDLG_H

#include "prefs.h"

#include "../../th/theme.h"
#include "../../tx/pages.h"

#include <X11/Intrinsic.h>

namespace ttrf {

class App;

class SettingsDialog {
public:
    explicit SettingsDialog(App* app);
    void show(Widget parent);

private:
    static void pressed_cb(void* data, int which);
    static void key_button_cb(Widget w, XtPointer data, XtPointer call);
    static void key_event_cb(Widget w, XtPointer data, XEvent* ev, Boolean* go_on);
    static void defaults_cb(Widget w, XtPointer data, XtPointer call);
    void pressed(int which);
    void keys_page(Widget page, int first_set, int sets);
    void label_key(int set, int action, int slot);
    void capture(int set, int action, int slot);
    void captured(KeySym k, bool cancel, bool clear);

    App* app_;
    tx::PagedDialog pages_;
    Prefs work_;                /* the keys as the dialog has them */
    Widget das_, arr_, sdf_, ghost_, style_, effects_, renderer_, scale_, theme_;
    Widget keys_[KS_COUNT][A_COUNT][KEY_SLOTS];
    th::List themes_;
    int cap_set_, cap_action_, cap_slot_;   /* -1: not waiting for a key */
};

} /* namespace ttrf */

#endif
