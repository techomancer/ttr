#include "ui.h"

#include "../../tx/textfield.h"

#include <stdlib.h>
#include <string.h>
#include <X11/Xatom.h>
#include <Xm/CascadeB.h>
#include <Xm/MessageB.h>
#include <Xm/PushB.h>
#include <Xm/RowColumn.h>
#include <Xm/SelectioB.h>
#include <Xm/Separator.h>
#include <Xm/TextF.h>
#include <Xm/ToggleB.h>

namespace ttrm {

namespace {

Win** g_wins;
int g_nwins, g_cap_wins;
int g_dialogs;

void menu_cb(Widget w, XtPointer data, XtPointer)
{
    Win* win = Win::of(w);
    if (win)
        win->command((int)(long)data);
}

void answer0_cb(Widget, XtPointer data, XtPointer) { *(int*)data = 0; }
void answer1_cb(Widget, XtPointer data, XtPointer) { *(int*)data = 1; }
void answer2_cb(Widget, XtPointer data, XtPointer) { *(int*)data = 2; }

Time now(Widget w)
{
    return XtLastTimestampProcessed(XtDisplay(w));
}

} /* namespace */

Win::Win(Widget shell) : shell_(shell)
{
    if (g_nwins == g_cap_wins) {
        int cap = g_cap_wins ? g_cap_wins * 2 : 8;
        Win** v = (Win**)realloc(g_wins, (size_t)cap * sizeof(Win*));
        if (!v)
            abort();
        g_wins = v;
        g_cap_wins = cap;
    }
    g_wins[g_nwins++] = this;
}

Win::~Win()
{
    for (int i = 0; i < g_nwins; i++)
        if (g_wins[i] == this) {
            g_wins[i] = g_wins[--g_nwins];
            break;
        }
}

Win* Win::of(Widget w)
{
    while (w && XtParent(w))
        w = XtParent(w);
    for (int i = 0; i < g_nwins; i++)
        if (g_wins[i]->shell_ == w)
            return g_wins[i];
    return 0;
}

int Win::count()
{
    return g_nwins;
}

Win* Win::at(int i)
{
    return g_wins[i];
}

Widget menu_item(Widget menu, const char* label, char mnemonic, const char* accel, int cmd)
{
    Widget w;
    if (accel) {
        XmString acc = XmStringCreateLocalized((char*)accel);
        w = XtVaCreateManagedWidget(label, xmPushButtonWidgetClass, menu, XmNmnemonic, mnemonic,
                                    XmNacceleratorText, acc, (char*)0);
        XmStringFree(acc);
    } else {
        w = XtVaCreateManagedWidget(label, xmPushButtonWidgetClass, menu, XmNmnemonic, mnemonic,
                                    (char*)0);
    }
    XtAddCallback(w, XmNactivateCallback, menu_cb, (XtPointer)(long)cmd);
    return w;
}

Widget toggle_item(Widget menu, const char* label, char mnemonic, bool radio, int cmd)
{
    Widget w = XtVaCreateManagedWidget(label, xmToggleButtonWidgetClass, menu,
                                       XmNmnemonic, mnemonic,
                                       XmNindicatorType, radio ? XmONE_OF_MANY : XmN_OF_MANY,
                                       XmNvisibleWhenOff, True, (char*)0);
    XtAddCallback(w, XmNvalueChangedCallback, menu_cb, (XtPointer)(long)cmd);
    return w;
}

void separator(Widget menu)
{
    XtVaCreateManagedWidget("sep", xmSeparatorWidgetClass, menu, (char*)0);
}

void set_label(Widget w, const char* s)
{
    XmString x = XmStringCreateLocalized((char*)s);
    XtVaSetValues(w, XmNlabelString, x, (char*)0);
    XmStringFree(x);
}

Widget menu_bar(Widget form, const char* const* titles, const char* mnemonics, int n,
                Widget* menus)
{
    Arg ba[4];
    Cardinal bn = 0;
    XtSetArg(ba[bn], XmNtopAttachment, XmATTACH_FORM); bn++;
    XtSetArg(ba[bn], XmNleftAttachment, XmATTACH_FORM); bn++;
    XtSetArg(ba[bn], XmNrightAttachment, XmATTACH_FORM); bn++;
    Widget bar = XmCreateMenuBar(form, (char*)"menuBar", ba, bn);
    XtManageChild(bar);
    for (int i = 0; i < n; i++) {
        menus[i] = XmCreatePulldownMenu(bar, (char*)titles[i], 0, 0);
        Widget c = XtVaCreateManagedWidget(titles[i], xmCascadeButtonWidgetClass, bar,
                                           XmNsubMenuId, menus[i],
                                           XmNmnemonic, mnemonics[i], (char*)0);
        if (i == n - 1)
            XtVaSetValues(bar, XmNmenuHelpWidget, c, (char*)0);
    }
    return bar;
}

int ask(Widget parent, const char* text, const char* ok, const char* other, const char* cancel)
{
    Widget dlg = XmCreateQuestionDialog(parent, (char*)"question", 0, 0);
    XmString s = XmStringGenerate((XtPointer)text, 0, XmCHARSET_TEXT, 0);
    XtVaSetValues(dlg, XmNmessageString, s, XmNdialogStyle, XmDIALOG_FULL_APPLICATION_MODAL,
                  (char*)0);
    XmStringFree(s);
    int answer = -1;
    const char* labels[3] = { ok, other, cancel };
    const char* names[3] = { "OK", "Help", "Cancel" };
    const char* res[3] = { XmNokLabelString, XmNhelpLabelString, XmNcancelLabelString };
    const char* cbs[3] = { XmNokCallback, XmNhelpCallback, XmNcancelCallback };
    XtCallbackProc procs[3] = { answer0_cb, answer1_cb, answer2_cb };
    for (int i = 0; i < 3; i++) {
        if (!labels[i]) {
            XtUnmanageChild(XtNameToWidget(dlg, names[i]));
            continue;
        }
        XmString l = XmStringCreateLocalized((char*)labels[i]);
        XtVaSetValues(dlg, res[i], l, (char*)0);
        XmStringFree(l);
        XtAddCallback(dlg, cbs[i], procs[i], (XtPointer)&answer);
    }
    XtVaSetValues(XtParent(dlg), XmNtitle, "ttrm", (char*)0);
    g_dialogs++;
    XtManageChild(dlg);
    XtAppContext ctx = XtWidgetToApplicationContext(parent);
    while (answer < 0 && XtIsManaged(dlg))
        XtAppProcessEvent(ctx, XtIMAll);
    int a = answer < 0 ? 2 : answer;
    XtDestroyWidget(XtParent(dlg));
    g_dialogs--;
    return a;
}

void tell(Widget parent, const char* text)
{
    ask(parent, text, "OK", 0, 0);
}

bool ask_text(Widget parent, const char* title, const char* label, const char* initial,
              ttr::Str* out)
{
    Widget dlg = XmCreatePromptDialog(parent, (char*)"prompt", 0, 0);
    tx::edit_fields(dlg);
    XtVaSetValues(XtParent(dlg), XmNtitle, title, (char*)0);
    XmString l = XmStringCreateLocalized((char*)label);
    XtVaSetValues(dlg, XmNselectionLabelString, l,
                  XmNdialogStyle, XmDIALOG_FULL_APPLICATION_MODAL, (char*)0);
    XmStringFree(l);
    XtUnmanageChild(XtNameToWidget(dlg, "Help"));
    Widget text = XtNameToWidget(dlg, "Text");
    if (text && initial) {
        XmTextFieldSetString(text, (char*)initial);
        XmTextFieldSetSelection(text, 0, XmTextFieldGetLastPosition(text), now(parent));
    }
    int answer = -1;
    XtAddCallback(dlg, XmNokCallback, answer0_cb, (XtPointer)&answer);
    XtAddCallback(dlg, XmNcancelCallback, answer2_cb, (XtPointer)&answer);
    g_dialogs++;
    XtManageChild(dlg);
    XtAppContext ctx = XtWidgetToApplicationContext(parent);
    while (answer < 0 && XtIsManaged(dlg))
        XtAppProcessEvent(ctx, XtIMAll);
    bool ok = answer == 0;
    if (ok && text) {
        char* v = XmTextFieldGetString(text);
        *out = v ? v : "";
        XtFree(v);
    }
    XtDestroyWidget(XtParent(dlg));
    g_dialogs--;
    return ok;
}

bool in_dialog()
{
    return g_dialogs > 0;
}

/* A key's text as UTF-8: the keyboard gives UTF-8, or Latin-1 on old
 * servers. */
int key_text(const char* in, int n, char* out, int cap)
{
    bool utf8 = true;
    for (int i = 0; i < n && utf8;) {
        unsigned char c = (unsigned char)in[i];
        int len = c < 0x80 ? 1 : (c & 0xe0) == 0xc0 ? 2 : (c & 0xf0) == 0xe0 ? 3
                : (c & 0xf8) == 0xf0 ? 4 : 0;
        if (!len || i + len > n)
            utf8 = false;
        for (int k = 1; utf8 && k < len; k++)
            if (((unsigned char)in[i + k] & 0xc0) != 0x80)
                utf8 = false;
        i += len ? len : 1;
    }
    int o = 0;
    for (int i = 0; i < n && o + 2 < cap; i++) {
        unsigned char c = (unsigned char)in[i];
        if (utf8 || c < 0x80) {
            out[o++] = (char)c;
        } else {
            out[o++] = (char)(0xc0 | (c >> 6));
            out[o++] = (char)(0x80 | (c & 0x3f));
        }
    }
    return o;
}

void ClipAtoms::init(Display* dpy)
{
    clipboard = XInternAtom(dpy, "CLIPBOARD", False);
    utf8 = XInternAtom(dpy, "UTF8_STRING", False);
    targets = XInternAtom(dpy, "TARGETS", False);
    text = XInternAtom(dpy, "TEXT", False);
}

Boolean convert_text(const ClipAtoms& a, const char* src, size_t len, Atom target, Atom* type,
                     XtPointer* value, unsigned long* length, int* format)
{
    if (!src)
        return False;
    if (target == a.targets) {
        Atom* t = (Atom*)XtMalloc(4 * sizeof(Atom));
        t[0] = a.targets;
        t[1] = a.utf8;
        t[2] = XA_STRING;
        t[3] = a.text;
        *value = (XtPointer)t;
        *length = 4;
        *type = XA_ATOM;
        *format = 32;
        return True;
    }
    char* v = XtMalloc((Cardinal)(len + 1));
    size_t o = 0;
    if (target == a.utf8) {
        memcpy(v, src, len);
        o = len;
        *type = a.utf8;
    } else if (target == XA_STRING || target == a.text) {
        /* Latin-1; other characters become '?'. */
        for (size_t i = 0; i < len;) {
            unsigned char c = (unsigned char)src[i];
            if (c < 0x80) {
                v[o++] = (char)c;
                i++;
            } else if ((c & 0xe0) == 0xc0 && i + 1 < len) {
                unsigned cp = ((c & 0x1fu) << 6) | ((unsigned char)src[i + 1] & 0x3f);
                v[o++] = (char)(cp < 256 ? cp : '?');
                i += 2;
            } else {
                v[o++] = '?';
                i += (c & 0xf0) == 0xe0 ? 3 : (c & 0xf8) == 0xf0 ? 4 : 1;
            }
        }
        *type = XA_STRING;
    } else {
        XtFree(v);
        return False;
    }
    v[o] = 0;
    *value = (XtPointer)v;
    *length = o;
    *format = 8;
    return True;
}

char* latin1_to_utf8(const char* s, unsigned long n, size_t* out)
{
    const unsigned char* p = (const unsigned char*)s;
    char* u = (char*)malloc(n * 2 + 1);
    size_t o = 0;
    for (unsigned long i = 0; u && i < n; i++) {
        if (p[i] < 0x80) {
            u[o++] = (char)p[i];
        } else {
            u[o++] = (char)(0xc0 | (p[i] >> 6));
            u[o++] = (char)(0x80 | (p[i] & 0x3f));
        }
    }
    *out = o;
    return u;
}

} /* namespace ttrm */
