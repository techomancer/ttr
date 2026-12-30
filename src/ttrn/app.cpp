/*
 * ttrn's window (ttrn/DESIGN.md): menus, files, Find and Replace, Go To
 * Line, the status bar and the settings. The editing itself is
 * tg::Editor's.
 */
#include "app.h"

#include "../../te/file.h"
#include "../../th/motif.h"
#include "../../tw/grid_widget.h"
#include "../../tx/dialog.h"
#include "../../tx/fontchooser.h"
#include "../../tx/scale.h"
#include "../../tx/textfield.h"
#include "../../tx/ttr.h"
#include "core/scale.h"
#include "core/settings.h"

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <unistd.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <X11/keysym.h>
#include <Xm/CascadeB.h>
#include <Xm/FileSB.h>
#include <Xm/Form.h>
#include <Xm/Label.h>
#include <Xm/MessageB.h>
#include <Xm/Protocols.h>
#include <Xm/PushB.h>
#include <Xm/RowColumn.h>
#include <Xm/SelectioB.h>
#include <Xm/Separator.h>
#include <Xm/TextF.h>
#include <Xm/ToggleB.h>

using ttr::Str;
using ttr::scaled;
using ttr::scaled_line;

namespace ttrn {

namespace {

App* g_app = 0;

/* TwGrid keeps the string's pointer: ones that live. */
const char* const k_texts[3] = { "auto", "sharp", "smooth" };
const char* const k_text_labels[3] = { "Automatic", "Sharp", "Smooth" };

int text_index(const char* v)
{
    for (int i = 0; i < 3; i++)
        if (v && strcmp(v, k_texts[i]) == 0)
            return i;
    return 0;
}

void menu_cb(Widget, XtPointer data, XtPointer)
{
    g_app->command((int)(long)data);
}

void toggle_cb(Widget, XtPointer data, XtPointer call)
{
    g_app->toggled((int)(long)data, ((XmToggleButtonCallbackStruct*)call)->set != False);
}

void close_cb(Widget, XtPointer, XtPointer)
{
    g_app->quit();
}

void answer_cb(Widget, XtPointer data, XtPointer)
{
    g_app->answered((int)(long)data);
}

void find_button_cb(Widget, XtPointer data, XtPointer)
{
    g_app->find_button((int)(long)data);
}

void tab_cb(Widget w, XtPointer, XtPointer call)
{
    g_app->tab_chosen(w, ((XmToggleButtonCallbackStruct*)call)->set != 0);
}

void tab_close_cb(Widget w, XtPointer, XtPointer)
{
    g_app->tab_close(w);
}

/* The middle button on a tab closes it. Motif's own button 2 on a
 * toggle starts a drag, which grabs the pointer: the tabs' translations
 * replace it with these actions. */
void close_tab_action(Widget w, XEvent*, String*, Cardinal*)
{
    g_app->tab_close(w);
}

void no_action(Widget, XEvent*, String*, Cardinal*)
{
}

XtTranslations tab_translations(Widget w)
{
    static XtTranslations t = 0;
    if (!t) {
        static XtActionsRec actions[] = {
            { (char*)"ttrnCloseTab", close_tab_action },
            { (char*)"ttrnNothing", no_action }
        };
        XtAppAddActions(XtWidgetToApplicationContext(w), actions, XtNumber(actions));
        t = XtParseTranslationTable("<Btn2Down>: ttrnNothing()\n"
                                    "<Btn2Up>: ttrnCloseTab()");
    }
    return t;
}

/* Button 1 dragged on a tab moves it among the others. */
void tab_motion(Widget w, XtPointer, XEvent* ev, Boolean*)
{
    g_app->tab_dragged(w, ev);
}

/* The tabs' close buttons: an 8x7 cross. */
const unsigned char k_close_bits[] = { 0xc3, 0x66, 0x3c, 0x18, 0x3c, 0x66, 0xc3 };

void settings_pressed(void* data, int which)
{
    ((App*)data)->settings_pressed(which);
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

Widget toggle_item(Widget menu, const char* label, char mnemonic, int cmd, bool on)
{
    Widget w = XtVaCreateManagedWidget(label, xmToggleButtonWidgetClass, menu,
                                       XmNmnemonic, mnemonic, XmNvisibleWhenOff, True,
                                       XmNset, on ? True : False, (char*)0);
    XtAddCallback(w, XmNvalueChangedCallback, toggle_cb, (XtPointer)(long)cmd);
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

Widget field(Widget parent, int columns)
{
    Widget w = XtVaCreateManagedWidget("field", xmTextFieldWidgetClass, parent,
                                       XmNcolumns, columns, (char*)0);
    tx::edit_field(w);
    return w;
}

Widget toggle(Widget parent, const char* label)
{
    return XtVaCreateManagedWidget(label, xmToggleButtonWidgetClass, parent, (char*)0);
}

void set_number(Widget w, int n)
{
    char b[32];
    sprintf(b, "%d", n);
    XmTextFieldSetString(w, b);
}

int get_number(Widget w, int fallback)
{
    char* v = XmTextFieldGetString(w);
    int n = v && *v ? atoi(v) : fallback;
    XtFree(v);
    return n;
}

const char* base_name(const char* p)
{
    const char* s = strrchr(p, '/');
    return s && s[1] ? s + 1 : p;
}

/* Write a setting that differs from its default; remove one that does
 * not, so that X resources keep their say. */
void put(ttr::SettingsFile* f, const char* name, const char* value, const char* dflt)
{
    if (strcmp(value, dflt) == 0)
        f->remove(name);
    else
        f->set(name, value);
}

void put_bool(ttr::SettingsFile* f, const char* name, bool value, bool dflt)
{
    put(f, name, value ? "true" : "false", dflt ? "true" : "false");
}

void put_int(ttr::SettingsFile* f, const char* name, int value, int dflt)
{
    char a[32], b[32];
    sprintf(a, "%d", value);
    sprintf(b, "%d", dflt);
    put(f, name, a, b);
}

} /* namespace */

Str session_path()
{
    Str s = settings_path();
    char path[1100];
    snprintf(path, sizeof(path), "%s", s.c_str());
    char* slash = strrchr(path, '/');
    if (slash)
        strcpy(slash + 1, "session");
    return Str(path);
}

Str settings_path()
{
    const char* xdg = getenv("XDG_CONFIG_HOME");
    const char* home = getenv("HOME");
    char path[1100];
    if (xdg && *xdg && strlen(xdg) < 1000)
        sprintf(path, "%s/ttrn/settings", xdg);
    else
        sprintf(path, "%.1000s/.config/ttrn/settings", home ? home : ".");
    return Str(path);
}

App::App(Widget top, const Options& o, const char* program)
    : top_(top), form_(0), bar_(0), tabs_(0), status_form_(0), status_pos_(0), status_info_(0),
      status_note_(0), menu_numbers_(0), menu_status_(0), menu_syntax_(0), menu_ws_(0),
      editor_(0), doc_(0), cur_(0), close_pixmap_(0), opt_(o), program_(program),
      answer_(-1), find_dlg_(0), find_what_(0), replace_label_(0), replace_with_(0),
      case_toggle_(0), word_toggle_(0), match_case_(false), whole_word_(false), opt_font_(0),
      opt_tab_(0), opt_indent_(0), opt_spaces_(0), opt_auto_(0), opt_numbers_(0), opt_line_(0),
      opt_ws_(0), opt_ruler_(0), opt_syntax_(0), opt_scheme_(0), opt_theme_(0), opt_scale_(0),
      opt_text_(0), opt_reopen_(0)
{
    g_app = this;
    th::find_theme(opt_.ui_theme.empty() ? tx::ttr_theme() : opt_.ui_theme.c_str(), &theme_);
    form_ = XtVaCreateWidget("form", xmFormWidgetClass, top_, (char*)0);
    make_menus(form_);
    make_tabs(form_);
    make_status(form_);
    tg::EditorSetup s;
    s.font = opt_.font.empty() ? opt_.auto_font.c_str() : opt_.font.c_str();
    s.fallback_fonts = opt_.fallback_fonts.empty() ? 0 : opt_.fallback_fonts.c_str();
    s.renderer = opt_.renderer.c_str();
    s.text_rendering = k_texts[text_index(opt_.text_rendering.c_str())];
    s.columns = 90;
    s.rows = 32;
    int w = 0, h = 0;
    if (sscanf(opt_.window_size.c_str(), "%dx%d", &w, &h) == 2 && w >= 20 && h >= 5) {
        s.columns = w;
        s.rows = h;
    }
    editor_ = new tg::Editor(form_, "editor", this, s);
    XtVaSetValues(editor_->widget(), XmNtopAttachment, XmATTACH_WIDGET, XmNtopWidget, bar_,
                  XmNleftAttachment, XmATTACH_FORM, XmNrightAttachment, XmATTACH_FORM,
                  XmNbottomAttachment, XmATTACH_WIDGET, XmNbottomWidget, status_form_,
                  (char*)0);
    set_scheme(opt_.scheme.c_str());
    add_doc();
    show_doc(0);
    apply_options();
    XtVaSetValues(form_, XmNinitialFocus, editor_->widget(), (char*)0);
    XtManageChild(form_);

    Atom wm_delete = XInternAtom(XtDisplay(top_), "WM_DELETE_WINDOW", False);
    XmAddWMProtocolCallback(top_, wm_delete, close_cb, 0);
    XtVaSetValues(top_, XmNdeleteResponse, XmDO_NOTHING, (char*)0);
    update_title();
}

App::~App()
{
    delete editor_;
    for (int i = 0; i < docs_.size(); i++)
        delete docs_[i];
    delete opt_font_;
}

void App::realized()
{
    editor_->focus();
    update_status();
}

const char* App::name(const Doc* d) const
{
    return !d || d->path.empty() ? "Untitled" : base_name(d->path.c_str());
}

/* ---- the window ---- */

void App::make_menus(Widget form)
{
    Arg ba[4];
    Cardinal bn = 0;
    XtSetArg(ba[bn], XmNtopAttachment, XmATTACH_FORM); bn++;
    XtSetArg(ba[bn], XmNleftAttachment, XmATTACH_FORM); bn++;
    XtSetArg(ba[bn], XmNrightAttachment, XmATTACH_FORM); bn++;
    bar_ = XmCreateMenuBar(form, (char*)"menuBar", ba, bn);
    XtManageChild(bar_);
    static const char* const titles[] = { "File", "Edit", "Search", "View", "Options", "Help" };
    static const char mnemonics[] = { 'F', 'E', 'S', 'V', 'O', 'H' };
    Widget m[6];
    for (int i = 0; i < 6; i++) {
        m[i] = XmCreatePulldownMenu(bar_, (char*)titles[i], 0, 0);
        Widget c = XtVaCreateManagedWidget(titles[i], xmCascadeButtonWidgetClass, bar_,
                                           XmNsubMenuId, m[i], XmNmnemonic, mnemonics[i],
                                           (char*)0);
        if (i == 5)
            XtVaSetValues(bar_, XmNmenuHelpWidget, c, (char*)0);
    }
    menu_item(m[0], "New", 'N', "Ctrl+N", CMD_NEW);
    menu_item(m[0], "New Tab", 'T', "Ctrl+T", CMD_NEW_TAB);
    menu_item(m[0], "New Window", 'W', "Ctrl+Shift+N", CMD_NEW_WINDOW);
    menu_item(m[0], "Open...", 'O', "Ctrl+O", CMD_OPEN);
    menu_item(m[0], "Open in New Tab...", 'p', "Ctrl+Shift+O", CMD_OPEN_TAB);
    menu_item(m[0], "Save", 'S', "Ctrl+S", CMD_SAVE);
    menu_item(m[0], "Save As...", 'A', "Ctrl+Shift+S", CMD_SAVE_AS);
    menu_item(m[0], "Reload", 'R', 0, CMD_RELOAD);
    separator(m[0]);
    menu_item(m[0], "Close Tab", 'C', "Ctrl+W", CMD_CLOSE_TAB);
    separator(m[0]);
    menu_item(m[0], "Exit", 'x', "Ctrl+Q", CMD_EXIT);

    menu_item(m[1], "Undo", 'U', "Ctrl+Z", CMD_UNDO);
    menu_item(m[1], "Redo", 'R', "Ctrl+Y", CMD_REDO);
    separator(m[1]);
    menu_item(m[1], "Cut", 't', "Ctrl+X", CMD_CUT);
    menu_item(m[1], "Copy", 'C', "Ctrl+C", CMD_COPY);
    menu_item(m[1], "Paste", 'P', "Ctrl+V", CMD_PASTE);
    menu_item(m[1], "Delete", 'D', "Del", CMD_DELETE);
    separator(m[1]);
    menu_item(m[1], "Select All", 'A', "Ctrl+A", CMD_SELECT_ALL);
    menu_item(m[1], "Time/Date", 'm', "F5", CMD_DATE);

    menu_item(m[2], "Find...", 'F', "Ctrl+F", CMD_FIND);
    menu_item(m[2], "Find Next", 'N', "F3", CMD_FIND_NEXT);
    menu_item(m[2], "Find Previous", 'v', "Shift+F3", CMD_FIND_PREV);
    menu_item(m[2], "Replace...", 'R', "Ctrl+H", CMD_REPLACE);
    separator(m[2]);
    menu_item(m[2], "Go To Line...", 'G', "Ctrl+G", CMD_GOTO);

    menu_numbers_ = toggle_item(m[3], "Line Numbers", 'L', CMD_LINE_NUMBERS, opt_.line_numbers);
    menu_status_ = toggle_item(m[3], "Status Bar", 'S', CMD_STATUS_BAR, opt_.status_bar);
    menu_syntax_ = toggle_item(m[3], "Syntax Colors", 'y', CMD_SYNTAX, opt_.syntax);
    menu_ws_ = toggle_item(m[3], "Spaces and Tabs", 'p', CMD_WHITESPACE, opt_.show_whitespace);
    separator(m[3]);
    menu_item(m[3], "Next Tab", 'N', "Ctrl+Tab", CMD_NEXT_TAB);
    menu_item(m[3], "Previous Tab", 'v', "Ctrl+Shift+Tab", CMD_PREV_TAB);

    menu_item(m[4], "Settings...", 'S', 0, CMD_SETTINGS);

    menu_item(m[5], "About ttrn", 'A', 0, CMD_ABOUT);
}

void App::make_status(Widget form)
{
    status_form_ = XtVaCreateWidget("statusBar", xmFormWidgetClass, form,
                                    XmNleftAttachment, XmATTACH_FORM,
                                    XmNrightAttachment, XmATTACH_FORM,
                                    XmNbottomAttachment, XmATTACH_FORM, (char*)0);
    status_info_ = XtVaCreateManagedWidget("info", xmLabelWidgetClass, status_form_,
                                           XmNrightAttachment, XmATTACH_FORM,
                                           XmNrightOffset, scaled(8),
                                           XmNtopAttachment, XmATTACH_FORM,
                                           XmNbottomAttachment, XmATTACH_FORM, (char*)0);
    status_pos_ = XtVaCreateManagedWidget("position", xmLabelWidgetClass, status_form_,
                                          XmNrightAttachment, XmATTACH_WIDGET,
                                          XmNrightWidget, status_info_,
                                          XmNrightOffset, scaled(24),
                                          XmNtopAttachment, XmATTACH_FORM,
                                          XmNbottomAttachment, XmATTACH_FORM, (char*)0);
    status_note_ = XtVaCreateManagedWidget("note", xmLabelWidgetClass, status_form_,
                                           XmNleftAttachment, XmATTACH_FORM,
                                           XmNleftOffset, scaled(6),
                                           XmNrightAttachment, XmATTACH_WIDGET,
                                           XmNrightWidget, status_pos_,
                                           XmNalignment, XmALIGNMENT_BEGINNING,
                                           XmNtopAttachment, XmATTACH_FORM,
                                           XmNbottomAttachment, XmATTACH_FORM, (char*)0);
    set_label(status_note_, " ");
    if (opt_.status_bar)
        XtManageChild(status_form_);
}

void App::update_title()
{
    char t[600];
    snprintf(t, sizeof(t), "%s%s - ttrn", doc_ && doc_->text.modified() ? "*" : "", name());
    XtVaSetValues(top_, XmNtitle, t, XmNiconName, name(), (char*)0);
}

void App::update_status(const char* note)
{
    if (!doc_ || !opt_.status_bar)
        return;
    te::Pos c = doc_->view.cursor();
    char pos[64];
    snprintf(pos, sizeof(pos), "Ln %ld, Col %d", c.line + 1, doc_->view.column_of(c) + 1);
    set_label(status_pos_, pos);
    const char* enc = "UTF-8";
    switch (doc_->text.encoding()) {
    case te::Document::UTF8_BOM: enc = "UTF-8 BOM"; break;
    case te::Document::UTF16LE: enc = "UTF-16 LE"; break;
    case te::Document::UTF16BE: enc = "UTF-16 BE"; break;
    default: break;
    }
    char info[96];
    const char* lang = opt_.syntax ? te::language_name(doc_->syntax.language()) : 0;
    snprintf(info, sizeof(info), "%s%s%s   %s%s", lang && *lang ? lang : "",
             lang && *lang ? "   " : "", enc, doc_->text.crlf() ? "CRLF" : "LF",
             editor_->overwrite() ? "   OVR" : "");
    set_label(status_info_, info);
    if (note)
        set_label(status_note_, *note ? note : " ");
}

/* ---- the documents and their tabs ---- */

/* A row of tabs under the menu bar, managed while two or more files are
 * open: with one, ttrn looks as Notepad does. */
void App::make_tabs(Widget form)
{
    tabs_ = XtVaCreateWidget("tabs", xmRowColumnWidgetClass, form,
                             XmNorientation, XmHORIZONTAL,
                             XmNpacking, XmPACK_TIGHT,
                             XmNspacing, 0, XmNmarginHeight, 0, XmNmarginWidth, 0,
                             XmNtopAttachment, XmATTACH_WIDGET, XmNtopWidget, bar_,
                             XmNleftAttachment, XmATTACH_FORM,
                             XmNrightAttachment, XmATTACH_FORM, (char*)0);
}

void App::make_close_pixmap()
{
    Pixel fg, bg;
    int depth;
    XtVaGetValues(tabs_, XmNforeground, &fg, XmNbackground, &bg, XmNdepth, &depth, (char*)0);
    close_pixmap_ = XCreatePixmapFromBitmapData(XtDisplay(tabs_),
                                                RootWindowOfScreen(XtScreen(tabs_)),
                                                (char*)k_close_bits, 8, 7, fg, bg,
                                                (unsigned)depth);
}

Doc* App::add_doc()
{
    Doc* d = new Doc;
    d->tab = XtVaCreateManagedWidget("tab", xmToggleButtonWidgetClass, tabs_,
                                     XmNindicatorOn, False,
                                     XmNshadowThickness, scaled_line(2),
                                     XmNfillOnSelect, True,
                                     XmNselectColor, tab_fill(),
                                     XmNtraversalOn, False,
                                     XmNmarginWidth, scaled(8), (char*)0);
    XtAddCallback(d->tab, XmNvalueChangedCallback, tab_cb, 0);
    XtOverrideTranslations(d->tab, tab_translations(d->tab));
    XtAddEventHandler(d->tab, Button1MotionMask, False, tab_motion, 0);
    if (!close_pixmap_)
        make_close_pixmap();
    d->close = XtVaCreateManagedWidget("close", xmPushButtonWidgetClass, tabs_,
                                       XmNlabelType, XmPIXMAP,
                                       XmNlabelPixmap, close_pixmap_,
                                       XmNshadowThickness, scaled_line(1),
                                       XmNhighlightThickness, 0,
                                       XmNtraversalOn, False,
                                       XmNmarginWidth, scaled(3), XmNmarginHeight, scaled(3),
                                       (char*)0);
    XtAddCallback(d->close, XmNactivateCallback, tab_close_cb, 0);
    docs_.push_back(d);
    setup_view(d);
    update_tab(d);
    return d;
}

Doc* App::fresh(int i)
{
    Doc* old = docs_[i];
    Doc* d = new Doc;
    d->tab = old->tab;
    d->close = old->close;
    docs_[i] = d;
    setup_view(d);
    if (doc_ == old) {
        doc_ = d;
        editor_->set_view(&d->view);
    }
    delete old;
    update_tab(d);
    return d;
}

void App::show_doc(int i)
{
    cur_ = i;
    doc_ = docs_[i];
    for (int k = 0; k < docs_.size(); k++)
        XmToggleButtonSetState(docs_[k]->tab, k == i, False);
    editor_->set_view(&doc_->view);
    update_title();
    update_status("");
}

bool App::close_doc(int i)
{
    Doc* d = docs_[i];
    if (d->text.modified()) {
        if (i != cur_)
            show_doc(i);
        if (!ask_to_save())
            return false;
    }
    if (docs_.size() == 1) {
        fresh(0);
        update_title();
        update_status("");
        return true;
    }
    XtDestroyWidget(d->tab);
    XtDestroyWidget(d->close);
    docs_.remove_at(i);
    /* The tab to the right takes its place, or the one to the left. */
    int next = cur_;
    if (i < cur_)
        next = cur_ - 1;
    else if (next >= docs_.size())
        next = docs_.size() - 1;
    show_doc(next);
    delete d;
    update_tabs();
    return true;
}

/* The same name, or the same file under another name (a link, ".."). */
int App::find_path(const char* path) const
{
    struct stat a, b;
    bool have = stat(path, &a) == 0;
    for (int i = 0; i < docs_.size(); i++) {
        const char* p = docs_[i]->path.c_str();
        if (!*p)
            continue;
        if (strcmp(p, path) == 0 ||
            (have && stat(p, &b) == 0 && a.st_dev == b.st_dev && a.st_ino == b.st_ino))
            return i;
    }
    return -1;
}

void App::load(int i, const char* path)
{
    Doc* d = fresh(i);
    d->path = path;
    int err = te::load_file(d->text, path, &d->mtime);
    if (err && err != ENOENT) {
        error("Cannot open", path, err);
        d = fresh(i);
    }
    if (err == ENOENT)
        d->mtime = 0;
    setup_view(d);
    update_tab(d);
    if (d == doc_) {
        editor_->set_view(&d->view);
        update_title();
        update_status(err == ENOENT ? "A new file: it is made when you save." : "");
    }
}

void App::open(const char* path)
{
    int at = find_path(path);
    if (at >= 0) {
        show_doc(at);
        check_disk();
        return;
    }
    /* An untouched "Untitled" gives way to the file. */
    if (doc_->path.empty() && !doc_->text.modified() && doc_->text.lines() == 1 &&
        doc_->text.length(0) == 0) {
        at = cur_;
    } else {
        add_doc();
        at = docs_.size() - 1;
        show_doc(at);
    }
    load(at, path);
    update_tabs();
}

void App::update_tabs()
{
    bool show = docs_.size() > 1;
    if (show == (XtIsManaged(tabs_) != False))
        return;
    if (show) {
        XtManageChild(tabs_);
        XtVaSetValues(editor_->widget(), XmNtopWidget, tabs_, (char*)0);
    } else {
        XtVaSetValues(editor_->widget(), XmNtopWidget, bar_, (char*)0);
        XtUnmanageChild(tabs_);
    }
}

void App::update_tab(Doc* d)
{
    char label[600];
    bool mod = d->text.modified();
    snprintf(label, sizeof(label), "%s%s", name(d), mod ? " *" : "");
    set_label(d->tab, label);
    d->shown_modified = mod;
}

/* The tabs work as radio buttons, kept by hand: choosing the current
 * tab again leaves it chosen. */
void App::tab_chosen(Widget tab, bool set)
{
    for (int i = 0; i < docs_.size(); i++) {
        if (docs_[i]->tab != tab)
            continue;
        if (i != cur_) {
            show_doc(i);
            check_disk();
        } else if (!set) {
            XmToggleButtonSetState(tab, True, False);
        }
    }
    editor_->focus();
}

/* While button 1 is held on a tab (the toggle has the pointer), the tab
 * changes places with the one under the pointer. */
void App::tab_dragged(Widget tab, XEvent* ev)
{
    if (ev->type != MotionNotify || docs_.size() < 2)
        return;
    int from = -1;
    for (int i = 0; i < docs_.size(); i++)
        if (docs_[i]->tab == tab)
            from = i;
    if (from < 0)
        return;
    int x, y;
    Window child;
    XTranslateCoordinates(XtDisplay(tab), XtWindow(tab), XtWindow(tabs_), ev->xmotion.x,
                          ev->xmotion.y, &x, &y, &child);
    int to = -1;
    for (int i = 0; i < docs_.size() && to < 0; i++) {
        Position tx, ty, cx;
        Dimension th, cw;
        XtVaGetValues(docs_[i]->tab, XmNx, &tx, XmNy, &ty, XmNheight, &th, (char*)0);
        XtVaGetValues(docs_[i]->close, XmNx, &cx, XmNwidth, &cw, (char*)0);
        if (x >= tx && x < cx + (int)cw && y >= ty && y < ty + (int)th)
            to = i;
    }
    if (to < 0 || to == from)
        return;
    Doc* d = docs_[from];
    docs_.remove_at(from);
    docs_.push_back(d);
    for (int i = docs_.size() - 1; i > to; i--)
        docs_[i] = docs_[i - 1];
    docs_[to] = d;
    for (int i = 0; i < docs_.size(); i++)
        if (docs_[i] == doc_)
            cur_ = i;
    place_tabs();
}

void App::place_tabs()
{
    for (int i = 0; i < docs_.size(); i++) {
        XtVaSetValues(docs_[i]->tab, XmNpositionIndex, 2 * i, (char*)0);
        XtVaSetValues(docs_[i]->close, XmNpositionIndex, 2 * i + 1, (char*)0);
    }
}

void App::tab_close(Widget w)
{
    for (int i = 0; i < docs_.size(); i++)
        if (docs_[i]->tab == w || docs_[i]->close == w) {
            close_doc(i);
            break;
        }
    editor_->focus();
}

void App::setup_view(Doc* d)
{
    te::View& v = d->view;
    v.tab_width = opt_.tab_width > 0 ? opt_.tab_width : 8;
    v.indent_width = opt_.indent_width > 0 ? opt_.indent_width : 0;
    v.insert_spaces = opt_.insert_spaces;
    v.auto_indent = opt_.auto_indent;
    v.show_whitespace = opt_.show_whitespace;
    v.set_syntax(opt_.syntax ? &d->syntax : 0);
    if (opt_.syntax)
        d->syntax.set_language(te::language_for(
            d->path.empty() ? "" : d->path.c_str(), d->text.line(0), d->text.length(0)));
}

void App::go_to_line(long line)
{
    doc_->view.goto_line(line);
    editor_->changed(true);
}

bool App::save()
{
    Doc* d = doc_;
    if (d->path.empty())
        return save_as();
    /* Changed by another program since it was read or saved? */
    struct stat st;
    if (d->mtime && stat(d->path.c_str(), &st) == 0 && st.st_mtime != d->mtime) {
        char m[1200];
        snprintf(m, sizeof(m), "%s has been changed by another program since it was opened.\n"
                               "Save over it?", d->path.c_str());
        if (ask(m, "Save", 0, "Cancel") != 0)
            return false;
    }
    int err = te::save_file(d->text, d->path.c_str(), &d->mtime);
    if (err) {
        error("Cannot save", d->path.c_str(), err);
        return false;
    }
    d->asked_disk = false;
    update_tab(d);
    update_title();
    update_status("Saved.");
    return true;
}

bool App::save_as()
{
    Doc* d = doc_;
    Str p;
    if (!ask_file("Save As", true, &p))
        return false;
    struct stat st;
    if (stat(p.c_str(), &st) == 0) {
        char m[1200];
        snprintf(m, sizeof(m), "%s exists. Replace it?", p.c_str());
        if (ask(m, "Replace", 0, "Cancel") != 0)
            return false;
    }
    Str old = d->path;
    time_t old_mtime = d->mtime;
    d->path = p;
    d->mtime = 0;
    if (!save()) {
        d->path = old;
        d->mtime = old_mtime;
        return false;
    }
    setup_view(d);
    editor_->changed(false);
    update_tab(d);
    update_title();
    return true;
}

/* True: go on (saved, or the changes dropped); false: cancelled. */
bool App::ask_to_save()
{
    if (!doc_->text.modified())
        return true;
    char m[700];
    snprintf(m, sizeof(m), "Save the changes to %s?", name());
    int a = ask(m, "Save", "Don't Save", "Cancel");
    if (a == 0)
        return save();
    return a == 1;
}

/* After the window gets the focus back, or a tab is chosen: a file
 * another program changed is offered for reloading, once per change,
 * never reloaded unasked. */
void App::check_disk()
{
    Doc* d = doc_;
    struct stat st;
    if (d->path.empty() || !d->mtime || d->asked_disk || stat(d->path.c_str(), &st) != 0 ||
        st.st_mtime == d->mtime)
        return;
    d->asked_disk = true;
    char m[1200];
    if (d->text.modified())
        snprintf(m, sizeof(m), "%s has been changed by another program.\n"
                               "Reload it and lose your changes?", d->path.c_str());
    else
        snprintf(m, sizeof(m), "%s has been changed by another program.\nReload it?",
                 d->path.c_str());
    if (ask(m, "Reload", 0, "Keep Mine") == 0) {
        long line = d->view.cursor().line;
        Str path = d->path;
        load(cur_, path.c_str());
        go_to_line(line + 1);
    }
}

/* ---- questions ---- */

/* 0 yes, 1 no, 2 cancel; 'no' 0: no such button. */
int App::ask(const char* text, const char* yes, const char* no, const char* cancel)
{
    Widget dlg = XmCreateQuestionDialog(top_, (char*)"question", 0, 0);
    XmString s = XmStringGenerate((XtPointer)text, 0, XmCHARSET_TEXT, 0);
    XmString y = XmStringCreateLocalized((char*)yes);
    XmString c = XmStringCreateLocalized((char*)cancel);
    XtVaSetValues(dlg, XmNmessageString, s, XmNokLabelString, y, XmNcancelLabelString, c,
                  XmNdialogStyle, XmDIALOG_FULL_APPLICATION_MODAL, (char*)0);
    XmStringFree(s);
    XmStringFree(y);
    XmStringFree(c);
    Widget help = XtNameToWidget(dlg, "Help");
    if (no) {
        XmString n = XmStringCreateLocalized((char*)no);
        XtVaSetValues(dlg, XmNhelpLabelString, n, (char*)0);
        XmStringFree(n);
        XtAddCallback(dlg, XmNhelpCallback, answer_cb, (XtPointer)1);
    } else if (help) {
        XtUnmanageChild(help);
    }
    XtVaSetValues(XtParent(dlg), XmNtitle, "ttrn", (char*)0);
    XtAddCallback(dlg, XmNokCallback, answer_cb, (XtPointer)0);
    XtAddCallback(dlg, XmNcancelCallback, answer_cb, (XtPointer)2);
    answer_ = -1;
    XtManageChild(dlg);
    XtAppContext ctx = XtWidgetToApplicationContext(top_);
    while (answer_ < 0 && XtIsManaged(dlg))
        XtAppProcessEvent(ctx, XtIMAll);
    int a = answer_ < 0 ? 2 : answer_;
    XtDestroyWidget(XtParent(dlg));
    return a;
}

void App::error(const char* what, const char* path, int err)
{
    char m[1400];
    snprintf(m, sizeof(m), "%s %s: %s", what, path, strerror(err));
    Widget dlg = XmCreateErrorDialog(top_, (char*)"error", 0, 0);
    XmString s = XmStringGenerate((XtPointer)m, 0, XmCHARSET_TEXT, 0);
    XtVaSetValues(dlg, XmNmessageString, s, XmNdialogStyle, XmDIALOG_FULL_APPLICATION_MODAL,
                  (char*)0);
    XmStringFree(s);
    XtUnmanageChild(XtNameToWidget(dlg, "Cancel"));
    XtUnmanageChild(XtNameToWidget(dlg, "Help"));
    XtVaSetValues(XtParent(dlg), XmNtitle, "ttrn", (char*)0);
    XtAddCallback(dlg, XmNokCallback, answer_cb, (XtPointer)0);
    answer_ = -1;
    XtManageChild(dlg);
    XtAppContext ctx = XtWidgetToApplicationContext(top_);
    while (answer_ < 0 && XtIsManaged(dlg))
        XtAppProcessEvent(ctx, XtIMAll);
    XtDestroyWidget(XtParent(dlg));
}

/* Open and Save As: Motif's file dialog, in the file's folder. */
bool App::ask_file(const char* title, bool saving, Str* out)
{
    Widget dlg = XmCreateFileSelectionDialog(top_, (char*)"fileDialog", 0, 0);
    tx::edit_fields(dlg);
    XtVaSetValues(XtParent(dlg), XmNtitle, title, (char*)0);
    XtVaSetValues(dlg, XmNdialogStyle, XmDIALOG_FULL_APPLICATION_MODAL, (char*)0);
    XtUnmanageChild(XtNameToWidget(dlg, "Help"));
    char dir[2048];
    if (!doc_->path.empty()) {
        snprintf(dir, sizeof(dir), "%s", doc_->path.c_str());
        char* slash = strrchr(dir, '/');
        if (slash && slash != dir)
            *slash = 0;
        else
            strcpy(dir, "/");
    } else if (!getcwd(dir, sizeof(dir))) {
        strcpy(dir, "/");
    }
    char mask[2100];
    snprintf(mask, sizeof(mask), "%s/*", strcmp(dir, "/") == 0 ? "" : dir);
    XmString m = XmStringCreateLocalized(mask);
    XtVaSetValues(dlg, XmNdirMask, m, (char*)0);
    XmStringFree(m);
    XmFileSelectionDoSearch(dlg, 0);
    if (saving) {
        char sel[2400];
        snprintf(sel, sizeof(sel), "%s/%s", strcmp(dir, "/") == 0 ? "" : dir, name());
        XmString s = XmStringCreateLocalized(sel);
        XtVaSetValues(dlg, XmNtextString, s, (char*)0);
        XmStringFree(s);
    }
    XtAddCallback(dlg, XmNokCallback, answer_cb, (XtPointer)0);
    XtAddCallback(dlg, XmNcancelCallback, answer_cb, (XtPointer)2);
    answer_ = -1;
    XtManageChild(dlg);
    XtAppContext ctx = XtWidgetToApplicationContext(top_);
    while (answer_ < 0 && XtIsManaged(dlg))
        XtAppProcessEvent(ctx, XtIMAll);
    bool ok = answer_ == 0;
    if (ok) {
        char* v = XmTextFieldGetString(XtNameToWidget(dlg, "Text"));
        ok = v && v[0] && v[strlen(v) - 1] != '/';
        if (ok)
            *out = v;
        XtFree(v);
    }
    XtDestroyWidget(XtParent(dlg));
    return ok;
}

bool App::ask_text(const char* title, const char* label, Str* out)
{
    Widget dlg = XmCreatePromptDialog(top_, (char*)"prompt", 0, 0);
    tx::edit_fields(dlg);
    XmString l = XmStringCreateLocalized((char*)label);
    XtVaSetValues(dlg, XmNselectionLabelString, l, XmNdialogStyle,
                  XmDIALOG_FULL_APPLICATION_MODAL, (char*)0);
    XmStringFree(l);
    XtUnmanageChild(XtNameToWidget(dlg, "Help"));
    XtVaSetValues(XtParent(dlg), XmNtitle, title, (char*)0);
    XtAddCallback(dlg, XmNokCallback, answer_cb, (XtPointer)0);
    XtAddCallback(dlg, XmNcancelCallback, answer_cb, (XtPointer)2);
    answer_ = -1;
    XtManageChild(dlg);
    XtAppContext ctx = XtWidgetToApplicationContext(top_);
    while (answer_ < 0 && XtIsManaged(dlg))
        XtAppProcessEvent(ctx, XtIMAll);
    bool ok = answer_ == 0;
    if (ok) {
        char* v = XmTextFieldGetString(XtNameToWidget(dlg, "Text"));
        *out = v ? v : "";
        XtFree(v);
    }
    XtDestroyWidget(XtParent(dlg));
    return ok;
}

/* ---- commands ---- */

bool App::editor_key(tg::Editor*, KeySym ks, unsigned state)
{
    bool ctrl = (state & ControlMask) != 0, shift = (state & ShiftMask) != 0;
    bool alt = (state & Mod1Mask) != 0;
    if (ctrl && !alt) {
        switch (ks) {
        case XK_n: case XK_N: command(shift ? CMD_NEW_WINDOW : CMD_NEW); return true;
        case XK_t: case XK_T: command(CMD_NEW_TAB); return true;
        case XK_o: case XK_O: command(shift ? CMD_OPEN_TAB : CMD_OPEN); return true;
        case XK_w: case XK_W: case XK_F4: command(CMD_CLOSE_TAB); return true;
        case XK_Tab: case XK_ISO_Left_Tab:
            command(shift || ks == XK_ISO_Left_Tab ? CMD_PREV_TAB : CMD_NEXT_TAB);
            return true;
        case XK_s: case XK_S: command(shift ? CMD_SAVE_AS : CMD_SAVE); return true;
        case XK_q: case XK_Q: command(CMD_EXIT); return true;
        case XK_f: case XK_F: command(CMD_FIND); return true;
        case XK_h: case XK_H: command(CMD_REPLACE); return true;
        case XK_g: case XK_G: command(CMD_GOTO); return true;
        default: break;
        }
    }
    /* Alt+1 to Alt+8: that tab; Alt+9: the last, as in browsers. */
    if (alt && !ctrl && ks >= XK_1 && ks <= XK_9) {
        int n = ks == XK_9 ? docs_.size() - 1 : (int)(ks - XK_1);
        if (n < docs_.size() && n != cur_) {
            show_doc(n);
            check_disk();
        }
        return true;
    }
    if (!ctrl && !alt) {
        if (ks == XK_F3) {
            command(shift ? CMD_FIND_PREV : CMD_FIND_NEXT);
            return true;
        }
        if (ks == XK_F5 && !shift) {
            command(CMD_DATE);
            return true;
        }
    }
    return false;
}

void App::editor_changed(tg::Editor*)
{
    if (doc_->text.modified() != doc_->shown_modified)
        update_tab(doc_);
    update_title();
    update_status();
}

void App::editor_focus(tg::Editor*, bool in)
{
    if (in)
        check_disk();
}

void App::command(int cmd)
{
    switch (cmd) {
    case CMD_NEW:
        if (ask_to_save()) {
            fresh(cur_);
            update_title();
            update_status("");
        }
        break;
    case CMD_NEW_TAB:
        add_doc();
        show_doc(docs_.size() - 1);
        update_tabs();
        break;
    case CMD_NEW_WINDOW: {
        /* Another ttrn of its own, as Notepad does; the double fork
         * leaves no child to wait for. */
        pid_t pid = fork();
        if (pid == 0) {
            if (fork() == 0) {
                execlp(program_.c_str(), program_.c_str(), "-new", (char*)0);
                _exit(127);
            }
            _exit(0);
        }
        if (pid > 0)
            waitpid(pid, 0, 0);
        break;
    }
    case CMD_OPEN: {
        /* In this tab, in place of its file; a file open in another tab
         * is shown there. */
        if (!ask_to_save())
            break;
        Str p;
        if (!ask_file("Open", false, &p))
            break;
        int at = find_path(p.c_str());
        if (at >= 0 && at != cur_) {
            show_doc(at);
            check_disk();
        } else {
            load(cur_, p.c_str());
        }
        break;
    }
    case CMD_OPEN_TAB: {
        Str p;
        if (ask_file("Open in New Tab", false, &p))
            open(p.c_str());
        break;
    }
    case CMD_SAVE:
        save();
        break;
    case CMD_SAVE_AS:
        save_as();
        break;
    case CMD_RELOAD:
        if (doc_->path.empty())
            break;
        if (doc_->text.modified()) {
            char m[700];
            snprintf(m, sizeof(m), "Reload %s and lose your changes?", name());
            if (ask(m, "Reload", 0, "Cancel") != 0)
                break;
        }
        {
            long line = doc_->view.cursor().line;
            Str path = doc_->path;
            load(cur_, path.c_str());
            go_to_line(line + 1);
        }
        break;
    case CMD_CLOSE_TAB:
        close_doc(cur_);
        break;
    case CMD_NEXT_TAB:
    case CMD_PREV_TAB:
        if (docs_.size() > 1) {
            int n = docs_.size();
            show_doc((cur_ + (cmd == CMD_NEXT_TAB ? 1 : n - 1)) % n);
            check_disk();
        }
        break;
    case CMD_EXIT:
        quit();
        break;
    case CMD_UNDO: editor_->undo(); break;
    case CMD_REDO: editor_->redo(); break;
    case CMD_CUT: editor_->cut(); break;
    case CMD_COPY: editor_->copy(); break;
    case CMD_PASTE: editor_->paste(); break;
    case CMD_DELETE: editor_->erase(); break;
    case CMD_SELECT_ALL: editor_->select_all(); break;
    case CMD_DATE: {
        char t[64];
        time_t now = time(0);
        strftime(t, sizeof(t), "%H:%M %Y-%m-%d", localtime(&now));
        doc_->view.type(t, strlen(t));
        editor_->changed(true);
        break;
    }
    case CMD_FIND: show_find(false); break;
    case CMD_REPLACE: show_find(true); break;
    case CMD_FIND_NEXT:
    case CMD_FIND_PREV:
        if (find_text_.empty())
            show_find(false);
        else
            find(cmd == CMD_FIND_NEXT);
        break;
    case CMD_GOTO: {
        Str v;
        char label[64];
        sprintf(label, "Line number (1-%ld):", doc_->text.lines());
        if (ask_text("Go To Line", label, &v) && atol(v.c_str()) > 0)
            go_to_line(atol(v.c_str()));
        break;
    }
    case CMD_SETTINGS: show_settings(); break;
    case CMD_ABOUT: {
        Widget dlg = XmCreateInformationDialog(top_, (char*)"about", 0, 0);
        XmString s = XmStringGenerate(
            (XtPointer) "ttrn, the To The Roots notepad\n\n"
                        "A plain text editor: ttrcode's editing without the rest.\n"
                        "Part of ttr, the To The Roots desktop.",
            0, XmCHARSET_TEXT, 0);
        XtVaSetValues(dlg, XmNmessageString, s, (char*)0);
        XmStringFree(s);
        XtUnmanageChild(XtNameToWidget(dlg, "Cancel"));
        XtUnmanageChild(XtNameToWidget(dlg, "Help"));
        XtVaSetValues(XtParent(dlg), XmNtitle, "About ttrn", (char*)0);
        XtManageChild(dlg);
        break;
    }
    default:
        break;
    }
    if (cmd != CMD_EXIT)
        editor_->focus();
}

/* View's toggles: shown at once and saved. */
void App::toggled(int cmd, bool on)
{
    switch (cmd) {
    case CMD_LINE_NUMBERS: opt_.line_numbers = on; break;
    case CMD_STATUS_BAR: opt_.status_bar = on; break;
    case CMD_SYNTAX: opt_.syntax = on; break;
    case CMD_WHITESPACE: opt_.show_whitespace = on; break;
    default: return;
    }
    apply_options();
    save_settings();
    editor_->focus();
}

void App::quit()
{
    for (int i = 0; i < docs_.size(); i++) {
        if (!docs_[i]->text.modified())
            continue;
        show_doc(i);
        if (!ask_to_save())
            return;
    }
    if (opt_.reopen_files)
        write_session();
    /* The window's size in cells, for the next start. */
    int cw = 0, ch = 0;
    editor_->cell_size(&cw, &ch);
    if (cw > 0 && ch > 0) {
        char ws[32];
        sprintf(ws, "%dx%d", editor_->source().cols(), editor_->source().rows());
        opt_.window_size = ws;
        save_settings();
    }
    exit(0);
}

/* "ttrn session 1", "current N", then "LINE PATH" for each tab with a
 * file, in the tabs' order. Untitled tabs are not kept. */
void App::write_session()
{
    Str path = session_path();
    ttr::make_parent_dirs(path.c_str());
    FILE* f = fopen(path.c_str(), "w");
    if (!f)
        return;
    fprintf(f, "ttrn session 1\n");
    int current = 0, n = 0;
    for (int i = 0; i < docs_.size(); i++) {
        if (docs_[i]->path.empty())
            continue;
        if (i == cur_)
            current = n;
        n++;
    }
    fprintf(f, "current %d\n", current);
    for (int i = 0; i < docs_.size(); i++)
        if (!docs_[i]->path.empty())
            fprintf(f, "%ld %s\n", docs_[i]->view.cursor().line + 1, docs_[i]->path.c_str());
    fclose(f);
}

/* Files that are gone since are left out, not made anew. */
void App::reopen()
{
    if (!opt_.reopen_files)
        return;
    FILE* f = fopen(session_path().c_str(), "r");
    if (!f)
        return;
    char line[4200];
    int current = 0, n = 0;
    int shown = -1;
    if (!fgets(line, sizeof(line), f) || strncmp(line, "ttrn session 1", 14) != 0) {
        fclose(f);
        return;
    }
    while (fgets(line, sizeof(line), f)) {
        size_t len = strlen(line);
        while (len && (line[len - 1] == '\n' || line[len - 1] == '\r'))
            line[--len] = 0;
        if (strncmp(line, "current ", 8) == 0) {
            current = atoi(line + 8);
            continue;
        }
        char* sp = strchr(line, ' ');
        struct stat st;
        if (!sp || sp[1] != '/' || stat(sp + 1, &st) != 0 || !S_ISREG(st.st_mode)) {
            n++;
            continue;
        }
        open(sp + 1);
        go_to_line(atol(line));
        if (n == current)
            shown = cur_;
        n++;
    }
    fclose(f);
    if (shown >= 0)
        show_doc(shown);
    else if (docs_.size() > 0)
        show_doc(0);
}

/* ---- find and replace ---- */

void App::find(bool forward)
{
    if (find_text_.empty())
        return;
    bool wrapped = false;
    if (!doc_->view.find(find_text_.c_str(), forward, match_case_, &wrapped, whole_word_)) {
        XBell(XtDisplay(top_), 0);
        char m[600];
        snprintf(m, sizeof(m), "Not found: %.500s", find_text_.c_str());
        update_status(m);
        return;
    }
    editor_->changed(true);
    update_status(wrapped ? "Search wrapped around." : "");
}

enum { FIND_NEXT, FIND_PREV, FIND_REPLACE, FIND_REPLACE_ALL, FIND_CLOSE };

void App::find_button(int which)
{
    char* v = XmTextFieldGetString(find_what_);
    find_text_ = v ? v : "";
    XtFree(v);
    v = XmTextFieldGetString(replace_with_);
    replace_text_ = v ? v : "";
    XtFree(v);
    match_case_ = XmToggleButtonGetState(case_toggle_) != False;
    whole_word_ = XmToggleButtonGetState(word_toggle_) != False;
    te::View& view = doc_->view;
    switch (which) {
    case FIND_NEXT:
    case FIND_PREV:
        find(which == FIND_NEXT);
        break;
    case FIND_REPLACE:
        /* Replace the hit if it is selected, then find the next one. */
        if (view.has_selection()) {
            size_t n;
            char* sel = view.copy(&n);
            bool hit = sel && n == strlen(find_text_.c_str()) &&
                       (match_case_ ? strncmp(sel, find_text_.c_str(), n) == 0
                                    : strncasecmp(sel, find_text_.c_str(), n) == 0);
            free(sel);
            if (hit) {
                view.paste(replace_text_.c_str(), strlen(replace_text_.c_str()));
                editor_->changed(true);
            }
        }
        find(true);
        break;
    case FIND_REPLACE_ALL:
        if (!find_text_.empty()) {
            int count = view.replace_all(find_text_.c_str(), replace_text_.c_str(), match_case_,
                                         whole_word_);
            editor_->changed(true);
            char m[100];
            sprintf(m, "%d replaced.", count);
            update_status(m);
        }
        break;
    default:
        XtUnmanageChild(find_dlg_);
        editor_->focus();
        break;
    }
}

/* One dialog for Find and Replace; Find hides the replace parts. */
void App::show_find(bool replace)
{
    if (!find_dlg_) {
        Arg a[2];
        XtSetArg(a[0], XmNautoUnmanage, False);
        find_dlg_ = XmCreateTemplateDialog(top_, (char*)"findDialog", a, 1);
        tx::fixed_size(find_dlg_);
        Widget work = XtVaCreateManagedWidget("work", xmFormWidgetClass, find_dlg_, (char*)0);
        XtVaCreateManagedWidget("Find what:", xmLabelWidgetClass, work,
                                XmNtopAttachment, XmATTACH_FORM, XmNtopOffset, scaled(6),
                                XmNleftAttachment, XmATTACH_FORM, (char*)0);
        find_what_ = XtVaCreateManagedWidget("what", xmTextFieldWidgetClass, work,
                                             XmNcolumns, 40,
                                             XmNtopAttachment, XmATTACH_FORM,
                                             XmNleftAttachment, XmATTACH_FORM,
                                             XmNleftOffset, scaled(96),
                                             XmNrightAttachment, XmATTACH_FORM, (char*)0);
        tx::edit_field(find_what_);
        replace_label_ = XtVaCreateManagedWidget("Replace with:", xmLabelWidgetClass, work,
                                                 XmNtopAttachment, XmATTACH_WIDGET,
                                                 XmNtopWidget, find_what_,
                                                 XmNtopOffset, scaled(10),
                                                 XmNleftAttachment, XmATTACH_FORM, (char*)0);
        replace_with_ = XtVaCreateManagedWidget("with", xmTextFieldWidgetClass, work,
                                                XmNcolumns, 40,
                                                XmNtopAttachment, XmATTACH_WIDGET,
                                                XmNtopWidget, find_what_,
                                                XmNtopOffset, scaled(4),
                                                XmNleftAttachment, XmATTACH_FORM,
                                                XmNleftOffset, scaled(96),
                                                XmNrightAttachment, XmATTACH_FORM, (char*)0);
        tx::edit_field(replace_with_);
        case_toggle_ = XtVaCreateManagedWidget("Match case", xmToggleButtonWidgetClass, work,
                                               XmNtopAttachment, XmATTACH_WIDGET,
                                               XmNtopWidget, replace_with_,
                                               XmNtopOffset, scaled(6),
                                               XmNleftAttachment, XmATTACH_FORM,
                                               XmNleftOffset, scaled(92), (char*)0);
        word_toggle_ = XtVaCreateManagedWidget("Whole words", xmToggleButtonWidgetClass, work,
                                               XmNtopAttachment, XmATTACH_OPPOSITE_WIDGET,
                                               XmNtopWidget, case_toggle_,
                                               XmNleftAttachment, XmATTACH_WIDGET,
                                               XmNleftWidget, case_toggle_,
                                               XmNleftOffset, scaled(16), (char*)0);
        static const char* const labels[] = { "Find Next", "Find Previous", "Replace",
                                              "Replace All", "Close" };
        for (int i = 0; i < 5; i++) {
            Widget b = XtVaCreateManagedWidget(labels[i], xmPushButtonWidgetClass, find_dlg_,
                                               (char*)0);
            XtAddCallback(b, XmNactivateCallback, find_button_cb, (XtPointer)(long)i);
            if (i == 0)
                XtVaSetValues(find_dlg_, XmNdefaultButton, b, (char*)0);
            if (i == 4)
                XtVaSetValues(find_dlg_, XmNcancelButton, b, (char*)0);
        }
    }
    XtVaSetValues(XtParent(find_dlg_), XmNtitle, replace ? "Replace" : "Find", (char*)0);
    /* The selection (one line of it) is what to find. */
    te::View& v = doc_->view;
    if (v.has_selection()) {
        size_t n;
        char* sel = v.copy(&n);
        if (sel && !memchr(sel, '\n', n))
            find_text_ = sel;
        free(sel);
    }
    XmTextFieldSetString(find_what_, (char*)find_text_.c_str());
    XmTextFieldSetString(replace_with_, (char*)replace_text_.c_str());
    XmToggleButtonSetState(case_toggle_, match_case_, False);
    XmToggleButtonSetState(word_toggle_, whole_word_, False);
    WidgetList kids;
    Cardinal nk;
    XtVaGetValues(find_dlg_, XmNchildren, &kids, XmNnumChildren, &nk, (char*)0);
    for (Cardinal i = 0; i < nk; i++) {
        const char* nm = XtName(kids[i]);
        if (strcmp(nm, "Replace") == 0 || strcmp(nm, "Replace All") == 0) {
            if (replace)
                XtManageChild(kids[i]);
            else
                XtUnmanageChild(kids[i]);
        }
    }
    if (replace) {
        XtManageChild(replace_label_);
        XtManageChild(replace_with_);
    } else {
        XtUnmanageChild(replace_label_);
        XtUnmanageChild(replace_with_);
    }
    XtVaSetValues(case_toggle_, XmNtopWidget, replace ? replace_with_ : find_what_, (char*)0);
    XtManageChild(find_dlg_);
    XmProcessTraversal(find_what_, XmTRAVERSE_CURRENT);
    XmTextFieldSetSelection(find_what_, 0, XmTextFieldGetLastPosition(find_what_),
                            XtLastTimestampProcessed(XtDisplay(top_)));
}

/* ---- options ---- */

void App::apply_options()
{
    for (int i = 0; i < docs_.size(); i++)
        setup_view(docs_[i]);
    tg::EditSource& src = editor_->source();
    src.set_line_numbers(opt_.line_numbers);
    tg::EditLook look;
    look.highlight_line = opt_.highlight_line;
    look.ruler = opt_.ruler > 0 ? opt_.ruler : 0;
    src.set_look(look);
    if (opt_.status_bar) {
        XtManageChild(status_form_);
        XtVaSetValues(editor_->widget(), XmNbottomAttachment, XmATTACH_WIDGET,
                      XmNbottomWidget, status_form_, (char*)0);
    } else {
        XtVaSetValues(editor_->widget(), XmNbottomAttachment, XmATTACH_FORM, (char*)0);
        XtUnmanageChild(status_form_);
    }
    XmToggleButtonSetState(menu_numbers_, opt_.line_numbers, False);
    XmToggleButtonSetState(menu_status_, opt_.status_bar, False);
    XmToggleButtonSetState(menu_syntax_, opt_.syntax, False);
    XmToggleButtonSetState(menu_ws_, opt_.show_whitespace, False);
    src.redraw_all();
    /* The view's width follows the gutter. */
    doc_->view.set_size(src.cols() - src.gutter() > 1 ? src.cols() - src.gutter() : 1,
                        src.rows() > 1 ? src.rows() : 1);
    editor_->changed(false);
}

void App::set_scheme(const char* name)
{
    th::find_scheme(name && *name ? name : "Light", &scheme_);
    tg::EditColors c;
    c.text = scheme_.get(th::SC_FOREGROUND);
    c.background = scheme_.get(th::SC_BACKGROUND);
    c.selected_text = scheme_.get(th::SC_SELECTION_FG);
    c.selected_background = scheme_.get(th::SC_SELECTION_BG);
    c.gutter_text = scheme_.get(th::SC_GUTTER_FG);
    c.gutter_background = scheme_.get(th::SC_GUTTER_BG);
    c.control = scheme_.get(th::SC_CONTROL);
    c.found_background = scheme_.get(th::SC_FIND_BG);
    c.cursor = scheme_.get(th::SC_CURSOR);
    c.syntax[te::SYN_NONE] = c.text;
    c.syntax[te::SYN_COMMENT] = scheme_.get(th::SC_COMMENT);
    c.syntax[te::SYN_KEYWORD] = scheme_.get(th::SC_KEYWORD);
    c.syntax[te::SYN_TYPE] = scheme_.get(th::SC_KEYWORD);
    c.syntax[te::SYN_STRING] = scheme_.get(th::SC_STRING);
    c.syntax[te::SYN_NUMBER] = scheme_.get(th::SC_NUMBER);
    c.syntax[te::SYN_PREPROC] = scheme_.get(th::SC_PREPROCESSOR);
    c.current_line = scheme_.get(th::SC_CURRENT_LINE);
    c.ruler = scheme_.get(th::SC_RULER);
    c.whitespace = scheme_.get(th::SC_WHITESPACE);
    editor_->source().set_colors(c);
    editor_->source().redraw_all();
    TwGridDamage(editor_->grid());
}

/* Widgets change colour in place; dialogs made later get the theme
 * through the resource database. */
void App::set_theme(const char* name)
{
    th::find_theme(name && *name ? name : tx::ttr_theme(), &theme_);
    XrmDatabase db = XtDatabase(XtDisplay(top_));
    th::apply_theme(&db, theme_);
    th::recolor(top_, theme_, twGridWidgetClass);
    for (int i = 0; i < docs_.size(); i++)
        XtVaSetValues(docs_[i]->tab, XmNselectColor, tab_fill(), (char*)0);
    /* The close buttons have the old colours in their pixmap. */
    Pixmap old = close_pixmap_;
    make_close_pixmap();
    for (int i = 0; i < docs_.size(); i++)
        XtVaSetValues(docs_[i]->close, XmNlabelPixmap, close_pixmap_, (char*)0);
    if (old)
        XFreePixmap(XtDisplay(top_), old);
}

/* The chosen tab is filled with the background's select shade, which
 * the theme's text stays readable on (a theme's toggle fill may not). */
Pixel App::tab_fill()
{
    return th::pixel(top_, th::motif_colors(theme_.get(th::ROLE_BACKGROUND)).select);
}

void App::save_settings()
{
    ttr::SettingsFile f;
    Str path = settings_path();
    f.load(path.c_str());
    Options d;
    put(&f, "font", opt_.font.c_str(), "");
    put_int(&f, "tabWidth", opt_.tab_width, d.tab_width);
    put_int(&f, "indentWidth", opt_.indent_width, d.indent_width);
    put_bool(&f, "insertSpaces", opt_.insert_spaces, d.insert_spaces);
    put_bool(&f, "autoIndent", opt_.auto_indent, d.auto_indent);
    put_bool(&f, "lineNumbers", opt_.line_numbers, d.line_numbers);
    put_bool(&f, "showWhitespace", opt_.show_whitespace, d.show_whitespace);
    put_bool(&f, "highlightLine", opt_.highlight_line, d.highlight_line);
    put_int(&f, "rulerColumn", opt_.ruler, d.ruler);
    put_bool(&f, "syntaxColors", opt_.syntax, d.syntax);
    put_bool(&f, "statusBar", opt_.status_bar, d.status_bar);
    put(&f, "colorScheme", opt_.scheme.c_str(), "");
    put(&f, "uiTheme", opt_.ui_theme.c_str(), "");
    put(&f, "uiScale", opt_.ui_scale.c_str(), "");
    put(&f, "textRendering", opt_.text_rendering.c_str(), "auto");
    put(&f, "windowSize", opt_.window_size.c_str(), "");
    put_bool(&f, "reopenFiles", opt_.reopen_files, d.reopen_files);
    static const char* const header[] = {
        "# ttrn's settings, written by Options > Settings. Lines are X resources",
        "# of class TTRn (\"name: value\"); a line overrides ~/.Xresources.", 0
    };
    f.set_header(header);
    f.save(path.c_str());
}

enum { PAGE_EDITOR, PAGE_APPEARANCE, PAGE_COUNT };

/* Made anew each time, from the current values. */
void App::show_settings()
{
    using tx::frame;
    using tx::note;
    using tx::row;
    settings_.destroy();
    delete opt_font_;
    opt_font_ = 0;
    static const char* const pages[PAGE_COUNT] = { "Editor", "Appearance" };
    settings_.create(top_, "settingsDialog", "Settings", pages, PAGE_COUNT);

    Widget pg = settings_.page(PAGE_EDITOR);
    Widget f = frame(pg, "Tabs and indentation");
    Widget r = row(f, "Tab width:");
    opt_tab_ = field(r, 3);
    note(r, "  Indent by:");
    opt_indent_ = field(r, 3);
    opt_spaces_ = toggle(row(f, ""), "Tab inserts spaces");
    opt_auto_ = toggle(row(f, ""), "Keep the indentation of the line above");
    f = frame(pg, "Show");
    opt_numbers_ = toggle(row(f, ""), "Line numbers");
    opt_line_ = toggle(row(f, ""), "The current line");
    opt_ws_ = toggle(row(f, ""), "Spaces and tabs");
    opt_syntax_ = toggle(row(f, ""), "Syntax colors (C, C++, Python, shell, make)");
    r = row(f, "Column marker:");
    opt_ruler_ = field(r, 4);
    note(r, "(0: none)");
    f = frame(pg, "Files");
    opt_reopen_ = toggle(row(f, ""), "Started without a file: reopen the files of last time");

    pg = settings_.page(PAGE_APPEARANCE);
    f = frame(pg, "Size");
    r = row(f, "UI scale:");
    opt_scale_ = tx::scale_drop_down(r, opt_.ui_scale.c_str());
    note(r, "menus, dialogs, scroll bars, the automatic font (next start)");
    f = frame(pg, "Text");
    r = row(f, "Font:");
    opt_font_ = new tx::FontChooser(r, "font", tx::FontChooser::FIXED |
                                                   tx::FontChooser::UNICODE |
                                                   tx::FontChooser::AUTOMATIC);
    opt_font_->set_automatic_preview(opt_.auto_font.c_str());
    r = row(f, "Rendering:");
    opt_text_ = tx::drop_down(r, "text", k_text_labels, 3, 3, 12);
    note(r, "smooth needs OpenGL; automatic: smooth from 18 pixels");
    f = frame(pg, "Colors");
    schemes_.clear();
    th::list_schemes(&schemes_);
    themes_.clear();
    th::list_themes(&themes_);
    int i;
    {
        int nn = schemes_.count() > themes_.count() + 1 ? schemes_.count() : themes_.count() + 1;
        const char** names = new const char*[nn + 1];
        for (i = 0; i < schemes_.count(); i++)
            names[i] = schemes_[i].name;
        r = row(f, "Color scheme:");
        opt_scheme_ = tx::drop_down(r, "scheme", names, schemes_.count(),
                                    schemes_.count() < 12 ? schemes_.count() : 12, 18);
        note(r, "the text; shared with ttrcode and ttrt");
        names[0] = "Same as ttr";
        for (i = 0; i < themes_.count(); i++)
            names[i + 1] = themes_[i].name;
        r = row(f, "UI theme:");
        opt_theme_ = tx::drop_down(r, "theme", names, themes_.count() + 1, 12, 18);
        note(r, "menus and dialogs");
        delete [] names;
    }
    settings_.finish(0, tx::PagedDialog::OK | tx::PagedDialog::APPLY | tx::PagedDialog::CANCEL,
                     ttrn::settings_pressed, this);

    set_number(opt_tab_, opt_.tab_width);
    set_number(opt_indent_, opt_.indent_width);
    XmToggleButtonSetState(opt_spaces_, opt_.insert_spaces, False);
    XmToggleButtonSetState(opt_auto_, opt_.auto_indent, False);
    XmToggleButtonSetState(opt_numbers_, opt_.line_numbers, False);
    XmToggleButtonSetState(opt_line_, opt_.highlight_line, False);
    XmToggleButtonSetState(opt_ws_, opt_.show_whitespace, False);
    XmToggleButtonSetState(opt_syntax_, opt_.syntax, False);
    set_number(opt_ruler_, opt_.ruler);
    XmToggleButtonSetState(opt_reopen_, opt_.reopen_files, False);
    opt_font_->set(opt_.font.c_str());
    tx::choose(opt_text_, text_index(opt_.text_rendering.c_str()));
    for (i = 0; i < schemes_.count(); i++)
        if (th::compare_names(schemes_[i].name, scheme_.name) == 0)
            tx::choose(opt_scheme_, i);
    tx::choose(opt_theme_, 0);
    for (i = 0; i < themes_.count(); i++)
        if (th::compare_names(themes_[i].name, opt_.ui_theme.c_str()) == 0)
            tx::choose(opt_theme_, i + 1);
    XtManageChild(settings_.dialog());
}

void App::settings_pressed(int which)
{
    if (which == tx::PagedDialog::CANCEL) {
        XtUnmanageChild(settings_.dialog());
        return;
    }
    opt_.tab_width = get_number(opt_tab_, opt_.tab_width);
    if (opt_.tab_width < 1 || opt_.tab_width > 32)
        opt_.tab_width = 8;
    opt_.indent_width = get_number(opt_indent_, opt_.indent_width);
    if (opt_.indent_width < 0 || opt_.indent_width > 32)
        opt_.indent_width = 0;
    opt_.insert_spaces = XmToggleButtonGetState(opt_spaces_) != False;
    opt_.auto_indent = XmToggleButtonGetState(opt_auto_) != False;
    opt_.line_numbers = XmToggleButtonGetState(opt_numbers_) != False;
    opt_.highlight_line = XmToggleButtonGetState(opt_line_) != False;
    opt_.show_whitespace = XmToggleButtonGetState(opt_ws_) != False;
    opt_.syntax = XmToggleButtonGetState(opt_syntax_) != False;
    opt_.reopen_files = XmToggleButtonGetState(opt_reopen_) != False;
    opt_.ruler = get_number(opt_ruler_, 0);
    if (opt_.ruler < 0)
        opt_.ruler = 0;
    opt_.ui_scale = tx::scale_drop_down_value(opt_scale_);
    Str font = opt_font_->get();
    if (strcmp(font.c_str(), opt_.font.c_str()) != 0) {
        opt_.font = font;
        editor_->set_font(opt_.font.empty() ? opt_.auto_font.c_str() : opt_.font.c_str());
    }
    int t = tx::chosen(opt_text_);
    const char* text = k_texts[t >= 0 && t < 3 ? t : 0];
    if (strcmp(text, opt_.text_rendering.c_str()) != 0) {
        opt_.text_rendering = text;
        XtVaSetValues(editor_->grid(), TwNtextRendering, text, (char*)0);
    }
    int sc = tx::chosen(opt_scheme_);
    if (sc >= 0 && sc < schemes_.count() && th::compare_names(schemes_[sc].name, scheme_.name)) {
        opt_.scheme = schemes_[sc].name;
        set_scheme(opt_.scheme.c_str());
    }
    int tm = tx::chosen(opt_theme_);
    Str theme = tm >= 1 && tm <= themes_.count() ? themes_[tm - 1].name : "";
    if (strcmp(theme.c_str(), opt_.ui_theme.c_str()) != 0) {
        opt_.ui_theme = theme;
        set_theme(theme.c_str());
    }
    apply_options();
    save_settings();
    if (which == tx::PagedDialog::OK) {
        XtUnmanageChild(settings_.dialog());
        editor_->focus();
    }
}

} /* namespace ttrn */
