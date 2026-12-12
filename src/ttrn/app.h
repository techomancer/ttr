/*
 * ttrn's window (ttrn/DESIGN.md): the menu bar, the text (tg::Editor) and
 * the status bar; one file per window, as in Notepad.
 */
#ifndef TTRN_APP_H
#define TTRN_APP_H

#include "../../te/document.h"
#include "../../te/syntax.h"
#include "../../te/view.h"
#include "../../tg/editor.h"
#include "../../th/scheme.h"
#include "../../th/theme.h"
#include "../../tx/pages.h"
#include "core/str.h"

#include <time.h>
#include <Xm/Xm.h>

namespace tx {
class FontChooser;
}

namespace ttrn {

/* What the settings file and the X resources say (main.cpp). */
struct Options {
    ttr::Str font;              /* "": auto_font */
    ttr::Str auto_font;         /* tt::pick_font() at the UI scale */
    ttr::Str fallback_fonts;
    int tab_width;
    int indent_width;           /* 0: the tab width */
    bool insert_spaces;
    bool auto_indent;
    bool line_numbers;
    bool show_whitespace;
    bool highlight_line;
    int ruler;                  /* column marker; 0: none */
    bool syntax;                /* colour C, C++, Python, shell, make */
    bool status_bar;
    ttr::Str scheme;            /* text colour scheme (th/scheme.h) */
    ttr::Str ui_theme;          /* "": ttr's */
    ttr::Str ui_scale;          /* "": ttr's; next start */
    ttr::Str text_rendering;    /* sharp, smooth, auto */
    ttr::Str renderer;          /* TwGrid's: auto, core, soft, gl; next start */
    ttr::Str window_size;       /* "WxH" in cells, last time */

    Options()
        : tab_width(8), indent_width(4), insert_spaces(true), auto_indent(true),
          line_numbers(false), show_whitespace(false), highlight_line(false), ruler(0),
          syntax(true), status_bar(true), text_rendering("auto"), renderer("auto")
    {
    }
};

/* The file being edited: made anew for New and Open. */
struct Doc {
    te::Document text;
    te::View view;
    te::Syntax syntax;

    Doc() : view(text), syntax(text) {}
};

/* ~/.config/ttrn/settings */
ttr::Str settings_path();

enum Command {
    CMD_NEW, CMD_NEW_WINDOW, CMD_OPEN, CMD_SAVE, CMD_SAVE_AS, CMD_RELOAD, CMD_EXIT,
    CMD_UNDO, CMD_REDO, CMD_CUT, CMD_COPY, CMD_PASTE, CMD_DELETE, CMD_SELECT_ALL, CMD_DATE,
    CMD_FIND, CMD_FIND_NEXT, CMD_FIND_PREV, CMD_REPLACE, CMD_GOTO,
    CMD_LINE_NUMBERS, CMD_STATUS_BAR, CMD_SYNTAX, CMD_WHITESPACE,
    CMD_SETTINGS, CMD_ABOUT
};

class App : public tg::EditorHost {
public:
    App(Widget top, const Options& o, const char* program);
    ~App();

    /* After XtRealizeWidget. */
    void realized();
    /* A file to edit; one that does not exist is made when saved. */
    void open(const char* path);
    void go_to_line(long line);
    void command(int cmd);
    /* Quit, after asking about unsaved changes. */
    void quit();

    /* tg::EditorHost */
    bool editor_key(tg::Editor* e, KeySym ks, unsigned state);
    void editor_changed(tg::Editor* e);
    void editor_focus(tg::Editor* e, bool in);

    /* Callbacks from the trampolines. */
    void find_button(int which);
    void settings_pressed(int which);
    void answered(int a) { answer_ = a; }
    void toggled(int cmd, bool on);

private:
    void make_menus(Widget form);
    void make_status(Widget form);
    void update_title();
    void update_status(const char* note = 0);
    void apply_options();
    void set_scheme(const char* name);
    void set_theme(const char* name);
    void save_settings();
    void show_settings();
    void show_find(bool replace);
    void find(bool forward);
    /* False when the user cancelled. */
    bool save();
    bool save_as();
    bool ask_to_save();
    bool ask_file(const char* title, bool saving, ttr::Str* out);
    bool ask_text(const char* title, const char* label, ttr::Str* out);
    int ask(const char* text, const char* yes, const char* no, const char* cancel);
    void error(const char* what, const char* path, int err);
    void check_disk();
    /* A new, empty Doc in place of the old one, set up as the options say. */
    void new_doc();
    void setup_view();
    const char* name() const;

    Widget top_, form_, bar_, status_form_, status_pos_, status_info_, status_note_;
    Widget menu_numbers_, menu_status_, menu_syntax_, menu_ws_;
    tg::Editor* editor_;
    Doc* doc_;
    ttr::Str path_;             /* empty: not saved yet */
    time_t mtime_;
    bool asked_disk_;           /* asked about this change on disk already */
    Options opt_;
    ttr::Str program_;          /* argv[0], for New Window */
    th::Scheme scheme_;
    int answer_;

    /* Find and Replace */
    Widget find_dlg_, find_what_, replace_label_, replace_with_, case_toggle_, word_toggle_;
    ttr::Str find_text_, replace_text_;
    bool match_case_, whole_word_;

    /* Settings */
    tx::PagedDialog settings_;
    tx::FontChooser* opt_font_;
    Widget opt_tab_, opt_indent_, opt_spaces_, opt_auto_, opt_numbers_, opt_line_, opt_ws_,
        opt_ruler_, opt_syntax_, opt_scheme_, opt_theme_, opt_scale_, opt_text_;
    th::List schemes_, themes_;

    App(const App&);
    App& operator=(const App&);
};

} /* namespace ttrn */

#endif
