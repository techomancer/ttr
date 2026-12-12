/*
 * src/ttrm/ui.h - what ttrm's windows share: a base class that finds
 * the window of a widget (one process has a directory window and file
 * windows opened from it), menu items that call the window's command(),
 * and modal questions.
 */
#ifndef TTRM_UI_H
#define TTRM_UI_H

#include "../core/str.h"

#include <Xm/Xm.h>

namespace ttrm {

class Win {
public:
    explicit Win(Widget shell);
    virtual ~Win();
    virtual void command(int cmd) = 0;
    /* Options > Settings changed the font, the colours or the theme
     * (look.h). */
    virtual void look_changed() {}
    Widget shell() const { return shell_; }
    /* The window a widget is in (any of its dialogs and menus too); 0
     * once the window is gone. */
    static Win* of(Widget w);
    /* Every window. */
    static int count();
    static Win* at(int i);

protected:
    Widget shell_;

private:
    Win(const Win&);
    Win& operator=(const Win&);
};

Widget menu_item(Widget menu, const char* label, char mnemonic, const char* accel, int cmd);
Widget toggle_item(Widget menu, const char* label, char mnemonic, bool radio, int cmd);
void separator(Widget menu);
void set_label(Widget w, const char* s);
/* A menu bar on a form, with pulldowns; the last is Help. */
Widget menu_bar(Widget form, const char* const* titles, const char* mnemonics, int n,
                Widget* menus);

/* A modal question: 0 for ok, 1 for other, 2 for cancel (or closed).
 * Null labels leave their buttons out. */
int ask(Widget parent, const char* text, const char* ok, const char* other, const char* cancel);
void tell(Widget parent, const char* text);
/* A line of text from the user; false when cancelled. */
bool ask_text(Widget parent, const char* title, const char* label, const char* initial,
              ttr::Str* out);
/* A question is open (in any window): no other may start. */
bool in_dialog();

/* A key's text as UTF-8: the keyboard gives UTF-8, or Latin-1 on old
 * servers. Returns the bytes written to out. */
int key_text(const char* in, int n, char* out, int cap);

/* The clipboard's atoms, and a selection's value for a target: UTF-8
 * text as UTF8_STRING, or Latin-1 (other characters as '?') for STRING
 * and TEXT; TARGETS lists them. False for other targets. */
struct ClipAtoms {
    Atom clipboard, utf8, targets, text;
    void init(Display* dpy);
};
Boolean convert_text(const ClipAtoms& a, const char* src, size_t len, Atom target, Atom* type,
                     XtPointer* value, unsigned long* length, int* format);
/* Latin-1 bytes as UTF-8 (malloc'd; null if memory ran out). */
char* latin1_to_utf8(const char* p, unsigned long n, size_t* out);

} /* namespace ttrm */

#endif
