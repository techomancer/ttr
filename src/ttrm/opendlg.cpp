/*
 * src/ttrm/opendlg.cpp - the Compare dialog (opendlg.h).
 */
#include "opendlg.h"

#include "../core/settings.h"
#include "../core/str.h"
#include "../../tx/appicon.h"
#include "../../tx/textfield.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>
#include <X11/Xatom.h>
#include <Xm/FileSB.h>
#include <Xm/Form.h>
#include <Xm/Label.h>
#include <Xm/List.h>
#include <Xm/Protocols.h>
#include <Xm/PushB.h>
#include <Xm/Separator.h>
#include <Xm/TextF.h>

namespace ttrm {

namespace {

enum { MAX_RECENT = 12 };

struct Recent {
    ttr::Str p[CP_COUNT];
};

ttr::Str recent_path()
{
    const char* xdg = getenv("XDG_CONFIG_HOME");
    const char* home = getenv("HOME");
    char path[1100];
    if (xdg && *xdg && strlen(xdg) < 1000)
        sprintf(path, "%s/ttrm/recent", xdg);
    else
        sprintf(path, "%.1000s/.config/ttrm/recent", home ? home : ".");
    return ttr::Str(path);
}

/* One comparison per line: the four paths separated by tabs. */
int load_recent(Recent* r, int cap)
{
    ttr::Str path = recent_path();
    FILE* f = fopen(path.c_str(), "r");
    if (!f)
        return 0;
    int n = 0;
    char line[4 * CP_PATH_MAX + 8];
    while (n < cap && fgets(line, sizeof(line), f)) {
        size_t l = strlen(line);
        while (l > 0 && (line[l - 1] == '\n' || line[l - 1] == '\r'))
            line[--l] = 0;
        char* p = line;
        for (int i = 0; i < CP_COUNT; i++) {
            char* tab = strchr(p, '\t');
            if (tab)
                *tab = 0;
            r[n].p[i] = p;
            p = tab ? tab + 1 : p + strlen(p);
        }
        if (!r[n].p[CP_LEFT].empty() && !r[n].p[CP_RIGHT].empty())
            n++;
    }
    fclose(f);
    return n;
}

/* A path with the home directory as ~, for the list. */
void shorten(const char* p, char* out, size_t cap)
{
    const char* home = getenv("HOME");
    size_t h = home ? strlen(home) : 0;
    if (h > 1 && strncmp(p, home, h) == 0 && (p[h] == '/' || p[h] == 0))
        snprintf(out, cap, "~%s", p + h);
    else
        snprintf(out, cap, "%s", p);
}

struct Dlg {
    Widget shell;
    Widget field[CP_COUNT];
    Widget list;
    Widget msg;
    int answer;          /* -1 open, 0 cancelled, 1 compare */
    int browse_answer;
    Recent recent[MAX_RECENT];
    int nrecent;
};

void set_msg(Dlg* d, const char* s)
{
    XmString x = XmStringCreateLocalized((char*)s);
    XtVaSetValues(d->msg, XmNlabelString, x, (char*)0);
    XmStringFree(x);
}

bool exists(const char* p, bool* dir)
{
    struct stat st;
    if (stat(p, &st) != 0)
        return false;
    *dir = S_ISDIR(st.st_mode);
    return true;
}

/* The fields' values, checked; a message and false if they will not do. */
bool check(Dlg* d)
{
    static const char* const names[CP_COUNT] = { "Left", "Right", "Base", "Output" };
    char v[CP_COUNT][CP_PATH_MAX];
    for (int i = 0; i < CP_COUNT; i++) {
        char* s = XmTextFieldGetString(d->field[i]);
        snprintf(v[i], sizeof(v[i]), "%s", s ? s : "");
        XtFree(s);
    }
    char m[CP_PATH_MAX + 80];
    for (int i = 0; i < CP_COUNT; i++) {
        bool need = i <= CP_RIGHT;
        if (!v[i][0] && need) {
            snprintf(m, sizeof(m), "%s is empty.", names[i]);
            set_msg(d, m);
            return false;
        }
    }
    if (!v[CP_BASE][0] && v[CP_OUTPUT][0]) {
        set_msg(d, "An output is for a merge: fill in Base as well.");
        return false;
    }
    bool three = v[CP_BASE][0] != 0;
    bool dir[CP_COUNT] = { false, false, false, false };
    for (int i = 0; i <= CP_BASE; i++) {
        if (!v[i][0])
            continue;
        if (!exists(v[i], &dir[i])) {
            snprintf(m, sizeof(m), "%s: %.4000s does not exist.", names[i], v[i]);
            set_msg(d, m);
            return false;
        }
        if (three && dir[i]) {
            snprintf(m, sizeof(m), "%s is a folder; a merge is of three files.", names[i]);
            set_msg(d, m);
            return false;
        }
    }
    return true;
}

void compare_cb(Widget, XtPointer cd, XtPointer)
{
    Dlg* d = (Dlg*)cd;
    if (check(d))
        d->answer = 1;
}

void cancel_cb(Widget, XtPointer cd, XtPointer)
{
    ((Dlg*)cd)->answer = 0;
}

void fill(Dlg* d, int k)
{
    if (k < 0 || k >= d->nrecent)
        return;
    for (int i = 0; i < CP_COUNT; i++)
        XmTextFieldSetString(d->field[i], (char*)d->recent[k].p[i].c_str());
    set_msg(d, "");
}

void pick_cb(Widget, XtPointer cd, XtPointer call)
{
    XmListCallbackStruct* cs = (XmListCallbackStruct*)call;
    fill((Dlg*)cd, cs->item_position - 1);
}

void pick_compare_cb(Widget w, XtPointer cd, XtPointer call)
{
    pick_cb(w, cd, call);
    compare_cb(w, cd, call);
}

struct Browse {
    int answer;
};

void browse_ok_cb(Widget, XtPointer cd, XtPointer)
{
    ((Browse*)cd)->answer = 1;
}

void browse_cancel_cb(Widget, XtPointer cd, XtPointer)
{
    ((Browse*)cd)->answer = 0;
}

/* A file selection box for field i. Files are picked as usual; for a
 * folder, go into it and press OK with no file selected. */
void browse(Dlg* d, int i)
{
    static const char* const titles[CP_COUNT] = {
        "Left - ttrm", "Right - ttrm", "Base - ttrm", "Output - ttrm"
    };
    char typed[CP_PATH_MAX];
    char* s = XmTextFieldGetString(d->field[i]);
    snprintf(typed, sizeof(typed), "%s", s ? s : "");
    XtFree(s);
    /* An empty field starts in the left one's folder. */
    bool borrowed = false;
    if (!typed[0] && i != CP_LEFT) {
        s = XmTextFieldGetString(d->field[CP_LEFT]);
        snprintf(typed, sizeof(typed), "%s", s ? s : "");
        XtFree(s);
        borrowed = typed[0] != 0;
    }
    char cwd[CP_PATH_MAX];
    if (!getcwd(cwd, sizeof(cwd)))
        strcpy(cwd, "/");
    /* cur: the typed path made absolute; dir: the folder to show; sel:
     * the Selection field, a file in it or the folder itself. */
    char cur[2 * CP_PATH_MAX + 2], dir[2 * CP_PATH_MAX + 2], sel[2 * CP_PATH_MAX + 4];
    if (!typed[0])
        snprintf(cur, sizeof(cur), "%s", cwd);
    else if (typed[0] == '/')
        snprintf(cur, sizeof(cur), "%s", typed);
    else
        snprintf(cur, sizeof(cur), "%s/%s", strcmp(cwd, "/") == 0 ? "" : cwd, typed);
    size_t cl = strlen(cur);
    while (cl > 1 && cur[cl - 1] == '/')
        cur[--cl] = 0;
    bool isdir = false;
    if (exists(cur, &isdir) && isdir) {
        snprintf(dir, sizeof(dir), "%s", cur);
    } else {
        snprintf(dir, sizeof(dir), "%s", cur);
        char* slash = strrchr(dir, '/');
        if (slash == dir)
            dir[1] = 0;
        else if (slash)
            *slash = 0;
    }
    if ((isdir || borrowed) && strcmp(dir, "/") != 0)
        snprintf(sel, sizeof(sel), "%s/", dir);
    else
        snprintf(sel, sizeof(sel), "%s", isdir || borrowed ? dir : cur);

    Browse b;
    b.answer = -1;
    Widget dlg = XmCreateFileSelectionDialog(d->shell, (char*)"browse", 0, 0);
    tx::edit_fields(dlg);
    XtVaSetValues(XtParent(dlg), XmNtitle, titles[i], (char*)0);
    XtVaSetValues(dlg, XmNdialogStyle, XmDIALOG_FULL_APPLICATION_MODAL, (char*)0);
    XtUnmanageChild(XtNameToWidget(dlg, "Help"));
    char mask[2 * CP_PATH_MAX + 6];
    snprintf(mask, sizeof(mask), "%s/*", strcmp(dir, "/") == 0 ? "" : dir);
    XmString m = XmStringCreateLocalized(mask);
    XtVaSetValues(dlg, XmNdirMask, m, (char*)0);
    XmStringFree(m);
    XmFileSelectionDoSearch(dlg, 0);
    XmTextFieldSetString(XtNameToWidget(dlg, "Text"), sel);
    XtAddCallback(dlg, XmNokCallback, browse_ok_cb, (XtPointer)&b);
    XtAddCallback(dlg, XmNcancelCallback, browse_cancel_cb, (XtPointer)&b);
    XtManageChild(dlg);
    XtAppContext ctx = XtWidgetToApplicationContext(d->shell);
    while (b.answer < 0 && XtIsManaged(dlg))
        XtAppProcessEvent(ctx, XtIMAll);
    if (b.answer == 1) {
        char* v = XmTextFieldGetString(XtNameToWidget(dlg, "Text"));
        char path[CP_PATH_MAX];
        snprintf(path, sizeof(path), "%s", v ? v : "");
        XtFree(v);
        size_t l = strlen(path);
        while (l > 1 && path[l - 1] == '/')
            path[--l] = 0;
        if (path[0]) {
            XmTextFieldSetString(d->field[i], path);
            XmTextFieldSetInsertionPosition(d->field[i], (XmTextPosition)l);
            set_msg(d, "");
        }
    }
    XtDestroyWidget(XtParent(dlg));
}

struct BrowseArg {
    Dlg* d;
    int i;
};

void browse_cb(Widget, XtPointer cd, XtPointer)
{
    BrowseArg* a = (BrowseArg*)cd;
    browse(a->d, a->i);
}

Widget label(Widget parent, const char* name, const char* text)
{
    XmString x = XmStringCreateLocalized((char*)text);
    Widget w = XtVaCreateWidget(name, xmLabelWidgetClass, parent, XmNlabelString, x,
                                XmNalignment, XmALIGNMENT_BEGINNING, (char*)0);
    XmStringFree(x);
    return w;
}

Widget button(Widget parent, const char* name, const char* text)
{
    XmString x = XmStringCreateLocalized((char*)text);
    Widget w = XtVaCreateWidget(name, xmPushButtonWidgetClass, parent, XmNlabelString, x,
                                (char*)0);
    XmStringFree(x);
    return w;
}

} /* namespace */

void add_recent(const char* left, const char* right, const char* base, const char* output)
{
    Recent r[MAX_RECENT];
    int n = load_recent(r, MAX_RECENT);
    const char* now[CP_COUNT] = { left, right, base ? base : "", output ? output : "" };
    ttr::Str path = recent_path();
    ttr::make_parent_dirs(path.c_str());
    char tmp[1200];
    snprintf(tmp, sizeof(tmp), "%s.new", path.c_str());
    FILE* f = fopen(tmp, "w");
    if (!f)
        return;
    fprintf(f, "%s\t%s\t%s\t%s\n", now[0], now[1], now[2], now[3]);
    int written = 1;
    for (int k = 0; k < n && written < MAX_RECENT; k++) {
        bool same = true;
        for (int i = 0; i < CP_COUNT; i++)
            if (strcmp(r[k].p[i].c_str(), now[i]) != 0)
                same = false;
        if (same)
            continue;
        fprintf(f, "%s\t%s\t%s\t%s\n", r[k].p[0].c_str(), r[k].p[1].c_str(),
                r[k].p[2].c_str(), r[k].p[3].c_str());
        written++;
    }
    if (fclose(f) != 0 || rename(tmp, path.c_str()) != 0)
        remove(tmp);
}

bool compare_dialog(Display* dpy, const char* icon_svg, const char* given,
                    char path[CP_COUNT][CP_PATH_MAX])
{
    static const char* const texts[CP_COUNT] = {
        "Left:", "Right:", "Base:", "Output:"
    };
    static const char* const names[CP_COUNT] = { "left", "right", "base", "output" };
    Dlg* d = new Dlg;
    d->answer = -1;
    d->nrecent = load_recent(d->recent, MAX_RECENT);

    d->shell = XtVaAppCreateShell(0, "TTRm", applicationShellWidgetClass, dpy,
                                  XmNtitle, "Compare - ttrm", XmNiconName, "ttrm",
                                  XmNdeleteResponse, XmDO_NOTHING, (char*)0);
    Atom del = XInternAtom(dpy, "WM_DELETE_WINDOW", False);
    XmAddWMProtocolCallback(d->shell, del, cancel_cb, (XtPointer)d);

    Widget form = XtVaCreateWidget("compare", xmFormWidgetClass, d->shell,
                                   XmNmarginWidth, 10, XmNmarginHeight, 10, (char*)0);

    /* From the bottom up, so that the list takes what the window grows by. */
    Widget ok = button(form, "compare", "Compare");
    Widget cancel = button(form, "cancel", "Cancel");
    XtVaSetValues(cancel, XmNrightAttachment, XmATTACH_FORM, XmNbottomAttachment,
                  XmATTACH_FORM, (char*)0);
    XtVaSetValues(ok, XmNrightAttachment, XmATTACH_WIDGET, XmNrightWidget, cancel,
                  XmNrightOffset, 8, XmNbottomAttachment, XmATTACH_FORM, XmNshowAsDefault, 1,
                  (char*)0);
    XtAddCallback(ok, XmNactivateCallback, compare_cb, (XtPointer)d);
    XtAddCallback(cancel, XmNactivateCallback, cancel_cb, (XtPointer)d);
    XtVaSetValues(form, XmNdefaultButton, ok, XmNcancelButton, cancel, (char*)0);

    Widget sep = XtVaCreateWidget("sep", xmSeparatorWidgetClass, form, XmNleftAttachment,
                                  XmATTACH_FORM, XmNrightAttachment, XmATTACH_FORM,
                                  XmNbottomAttachment, XmATTACH_WIDGET, XmNbottomWidget, ok,
                                  XmNbottomOffset, 8, (char*)0);
    d->msg = label(form, "message", " ");
    XtVaSetValues(d->msg, XmNleftAttachment, XmATTACH_FORM, XmNrightAttachment, XmATTACH_FORM,
                  XmNbottomAttachment, XmATTACH_WIDGET, XmNbottomWidget, sep,
                  XmNbottomOffset, 6, (char*)0);
    Widget note = label(form, "note", "Base and Output are for a merge; "
                                      "without Output it is saved over Base.");
    XtVaSetValues(note, XmNleftAttachment, XmATTACH_FORM, XmNrightAttachment, XmATTACH_FORM,
                  XmNbottomAttachment, XmATTACH_WIDGET, XmNbottomWidget, d->msg,
                  XmNbottomOffset, 4, (char*)0);

    Widget lab[CP_COUNT];
    Dimension lw = 0;
    for (int i = 0; i < CP_COUNT; i++) {
        lab[i] = label(form, names[i], texts[i]);
        Dimension w = 0;
        XtVaGetValues(lab[i], XmNwidth, &w, (char*)0);
        if (w > lw)
            lw = w;
    }
    static BrowseArg args[CP_COUNT];
    Widget below = note;
    for (int i = CP_COUNT - 1; i >= 0; i--) {
        Widget b = button(form, "browse", "Browse...");
        XtVaSetValues(b, XmNrightAttachment, XmATTACH_FORM, XmNbottomAttachment, XmATTACH_WIDGET,
                      XmNbottomWidget, below, XmNbottomOffset, i == CP_OUTPUT ? 8 : 4,
                      (char*)0);
        d->field[i] = XtVaCreateWidget(names[i], xmTextFieldWidgetClass, form, XmNcolumns, 56,
                                       XmNleftAttachment, XmATTACH_FORM,
                                       XmNleftOffset, (int)lw + 10,
                                       XmNrightAttachment, XmATTACH_WIDGET, XmNrightWidget, b,
                                       XmNrightOffset, 6, XmNtopAttachment,
                                       XmATTACH_OPPOSITE_WIDGET, XmNtopWidget, b,
                                       XmNbottomAttachment, XmATTACH_OPPOSITE_WIDGET,
                                       XmNbottomWidget, b, (char*)0);
        tx::edit_field(d->field[i]);
        XtAddCallback(d->field[i], XmNactivateCallback, compare_cb, (XtPointer)d);
        XtVaSetValues(lab[i], XmNleftAttachment, XmATTACH_FORM, XmNtopAttachment,
                      XmATTACH_OPPOSITE_WIDGET, XmNtopWidget, b, XmNbottomAttachment,
                      XmATTACH_OPPOSITE_WIDGET, XmNbottomWidget, b, (char*)0);
        args[i].d = d;
        args[i].i = i;
        XtAddCallback(b, XmNactivateCallback, browse_cb, (XtPointer)&args[i]);
        XtManageChild(b);
        XtManageChild(d->field[i]);
        XtManageChild(lab[i]);
        below = b;
    }

    Widget rl = label(form, "recentLabel", "Recent comparisons:");
    XtVaSetValues(rl, XmNleftAttachment, XmATTACH_FORM, XmNtopAttachment, XmATTACH_FORM,
                  (char*)0);
    Arg a[8];
    int na = 0;
    XtSetArg(a[na], XmNvisibleItemCount, 6); na++;
    XtSetArg(a[na], XmNselectionPolicy, XmBROWSE_SELECT); na++;
    XtSetArg(a[na], XmNscrollBarDisplayPolicy, XmSTATIC); na++;
    XtSetArg(a[na], XmNlistSizePolicy, XmCONSTANT); na++;
    d->list = XmCreateScrolledList(form, (char*)"recent", a, na);
    XtVaSetValues(XtParent(d->list), XmNleftAttachment, XmATTACH_FORM, XmNrightAttachment,
                  XmATTACH_FORM, XmNtopAttachment, XmATTACH_WIDGET, XmNtopWidget, rl,
                  XmNtopOffset, 4, XmNbottomAttachment, XmATTACH_WIDGET, XmNbottomWidget, below,
                  XmNbottomOffset, 10, (char*)0);
    for (int k = 0; k < d->nrecent; k++) {
        char item[4 * CP_PATH_MAX + 32];
        char p[CP_PATH_MAX];
        item[0] = 0;
        static const int order[3] = { CP_LEFT, CP_BASE, CP_RIGHT };
        for (int j = 0; j < 3; j++) {
            const ttr::Str& s = d->recent[k].p[order[j]];
            if (s.empty())
                continue;
            shorten(s.c_str(), p, sizeof(p));
            if (item[0])
                strcat(item, "   |   ");
            strncat(item, p, sizeof(item) - strlen(item) - 1);
        }
        XmString x = XmStringCreateLocalized(item);
        XmListAddItemUnselected(d->list, x, 0);
        XmStringFree(x);
    }
    XtAddCallback(d->list, XmNbrowseSelectionCallback, pick_cb, (XtPointer)d);
    XtAddCallback(d->list, XmNdefaultActionCallback, pick_compare_cb, (XtPointer)d);

    XtManageChild(ok);
    XtManageChild(cancel);
    XtManageChild(sep);
    XtManageChild(d->msg);
    XtManageChild(note);
    XtManageChild(rl);
    XtManageChild(d->list);
    XtManageChild(form);

    if (given && *given)
        XmTextFieldSetString(d->field[CP_LEFT], (char*)given);
    XtVaSetValues(form, XmNinitialFocus, d->field[given && *given ? CP_RIGHT : CP_LEFT],
                  (char*)0);

    XtRealizeWidget(d->shell);
    if (icon_svg)
        tx::set_app_icon(d->shell, icon_svg);
    XtAppContext ctx = XtDisplayToApplicationContext(dpy);
    while (d->answer < 0)
        XtAppProcessEvent(ctx, XtIMAll);

    bool ok_ = d->answer == 1;
    if (ok_)
        for (int i = 0; i < CP_COUNT; i++) {
            char* s = XmTextFieldGetString(d->field[i]);
            snprintf(path[i], CP_PATH_MAX, "%s", s ? s : "");
            XtFree(s);
        }
    XtDestroyWidget(d->shell);
    XSync(dpy, False);
    delete d;
    return ok_;
}

} /* namespace ttrm */
