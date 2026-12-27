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
    : top_(top), form_(0), bar_(0), status_form_(0), status_pos_(0), status_info_(0),
      status_note_(0), menu_numbers_(0), menu_status_(0), menu_syntax_(0), menu_ws_(0),
      editor_(0), doc_(0), mtime_(0), asked_disk_(false), opt_(o), program_(program),
      answer_(-1), find_dlg_(0), find_what_(0), replace_label_(0), replace_with_(0),
      case_toggle_(0), word_toggle_(0), match_case_(false), whole_word_(false), opt_font_(0),
      opt_tab_(0), opt_indent_(0), opt_spaces_(0), opt_auto_(0), opt_numbers_(0), opt_line_(0),
      opt_ws_(0), opt_ruler_(0), opt_syntax_(0), opt_scheme_(0), opt_theme_(0), opt_scale_(0),
      opt_text_(0)
{
    g_app = this;
    form_ = XtVaCreateWidget("form", xmFormWidgetClass, top_, (char*)0);
    make_menus(form_);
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
    new_doc();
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
    delete doc_;
    delete opt_font_;
}

void App::realized()
{
    editor_->focus();
    update_status();
}

const char* App::name() const
{
    return path_.empty() ? "Untitled" : base_name(path_.c_str());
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
    menu_item(m[0], "New Window", 'W', "Ctrl+Shift+N", CMD_NEW_WINDOW);
    menu_item(m[0], "Open...", 'O', "Ctrl+O", CMD_OPEN);
    menu_item(m[0], "Save", 'S', "Ctrl+S", CMD_SAVE);
    menu_item(m[0], "Save As...", 'A', "Ctrl+Shift+S", CMD_SAVE_AS);
    menu_item(m[0], "Reload", 'R', 0, CMD_RELOAD);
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

/* ---- the document ---- */

void App::new_doc()
{
    Doc* old = doc_;
    doc_ = new Doc;
    setup_view();
    editor_->set_view(&doc_->view);
    delete old;
    asked_disk_ = false;
}

void App::setup_view()
{
    te::View& v = doc_->view;
    v.tab_width = opt_.tab_width > 0 ? opt_.tab_width : 8;
    v.indent_width = opt_.indent_width > 0 ? opt_.indent_width : 0;
    v.insert_spaces = opt_.insert_spaces;
    v.auto_indent = opt_.auto_indent;
    v.show_whitespace = opt_.show_whitespace;
    v.set_syntax(opt_.syntax ? &doc_->syntax : 0);
    if (opt_.syntax)
        doc_->syntax.set_language(te::language_for(
            path_.empty() ? "" : path_.c_str(), doc_->text.line(0), doc_->text.length(0)));
}

void App::open(const char* path)
{
    path_ = path;
    new_doc();
    int err = te::load_file(doc_->text, path, &mtime_);
    if (err && err != ENOENT) {
        error("Cannot open", path, err);
        path_ = "";
        new_doc();
        mtime_ = 0;
    }
    if (err == ENOENT)
        mtime_ = 0;
    setup_view();
    editor_->set_view(&doc_->view);
    update_title();
    update_status(err == ENOENT ? "A new file: it is made when you save." : "");
}

void App::go_to_line(long line)
{
    doc_->view.goto_line(line);
    editor_->changed(true);
}

bool App::save()
{
    if (path_.empty())
        return save_as();
    /* Changed by another program since it was read or saved? */
    struct stat st;
    if (mtime_ && stat(path_.c_str(), &st) == 0 && st.st_mtime != mtime_) {
        char m[1200];
        snprintf(m, sizeof(m), "%s has been changed by another program since it was opened.\n"
                               "Save over it?", path_.c_str());
        if (ask(m, "Save", 0, "Cancel") != 0)
            return false;
    }
    int err = te::save_file(doc_->text, path_.c_str(), &mtime_);
    if (err) {
        error("Cannot save", path_.c_str(), err);
        return false;
    }
    asked_disk_ = false;
    update_title();
    update_status("Saved.");
    return true;
}

bool App::save_as()
{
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
    Str old = path_;
    path_ = p;
    mtime_ = 0;
    if (!save()) {
        path_ = old;
        return false;
    }
    setup_view();
    editor_->changed(false);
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

/* After the window gets the focus back: a file another program changed
 * is offered for reloading, once per change, never reloaded unasked. */
void App::check_disk()
{
    struct stat st;
    if (path_.empty() || !mtime_ || asked_disk_ || stat(path_.c_str(), &st) != 0 ||
        st.st_mtime == mtime_)
        return;
    asked_disk_ = true;
    char m[1200];
    if (doc_->text.modified())
        snprintf(m, sizeof(m), "%s has been changed by another program.\n"
                               "Reload it and lose your changes?", path_.c_str());
    else
        snprintf(m, sizeof(m), "%s has been changed by another program.\nReload it?",
                 path_.c_str());
    if (ask(m, "Reload", 0, "Keep Mine") == 0) {
        long line = doc_->view.cursor().line;
        open(path_.c_str());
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
    if (!path_.empty()) {
        snprintf(dir, sizeof(dir), "%s", path_.c_str());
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
        case XK_o: case XK_O: command(CMD_OPEN); return true;
        case XK_s: case XK_S: command(shift ? CMD_SAVE_AS : CMD_SAVE); return true;
        case XK_q: case XK_Q: command(CMD_EXIT); return true;
        case XK_f: case XK_F: command(CMD_FIND); return true;
        case XK_h: case XK_H: command(CMD_REPLACE); return true;
        case XK_g: case XK_G: command(CMD_GOTO); return true;
        default: break;
        }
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
            path_ = "";
            mtime_ = 0;
            new_doc();
            update_title();
            update_status("");
        }
        break;
    case CMD_NEW_WINDOW: {
        /* Another ttrn of its own, as Notepad does; the double fork
         * leaves no child to wait for. */
        pid_t pid = fork();
        if (pid == 0) {
            if (fork() == 0) {
                execlp(program_.c_str(), program_.c_str(), (char*)0);
                _exit(127);
            }
            _exit(0);
        }
        if (pid > 0)
            waitpid(pid, 0, 0);
        break;
    }
    case CMD_OPEN: {
        if (!ask_to_save())
            break;
        Str p;
        if (ask_file("Open", false, &p))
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
        if (path_.empty())
            break;
        if (doc_->text.modified()) {
            char m[700];
            snprintf(m, sizeof(m), "Reload %s and lose your changes?", name());
            if (ask(m, "Reload", 0, "Cancel") != 0)
                break;
        }
        {
            long line = doc_->view.cursor().line;
            open(path_.c_str());
            go_to_line(line + 1);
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
    if (!ask_to_save())
        return;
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
    setup_view();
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
    th::Theme t;
    th::find_theme(name && *name ? name : tx::ttr_theme(), &t);
    XrmDatabase db = XtDatabase(XtDisplay(top_));
    th::apply_theme(&db, t);
    th::recolor(top_, t, twGridWidgetClass);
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
