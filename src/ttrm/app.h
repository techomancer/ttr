/*
 * src/ttrm/app.h - ttrm's window for a two-way file comparison
 * (ttrm/DESIGN.md section 5): two panes on one row map, the overview bar
 * left of them, the strip between them, a scroll bar, a status line.
 * Both sides can be edited; differences are copied across with the
 * strip's arrows or Alt+arrows, and each edit is compared again around
 * where it was (E8).
 */
#ifndef TTRM_APP_H
#define TTRM_APP_H

#include "compare.h"
#include "look.h"
#include "ui.h"

#include "../../te/syntax.h"
#include "../../te/view.h"
#include "../../tg/editsource.h"
#include "../../th/scheme.h"
#include "../../tw/grid_widget.h"
#include "../../tv/diff.h"
#include "../core/str.h"

#include <Xm/Xm.h>

namespace ttrm {

/* The font, its rendering and the colours are the Look's (look.h). */
struct AppOptions {
    const char* fallback_fonts;
    const char* renderer;
    int tab_width;
    bool line_numbers;
    bool show_whitespace;
    Options compare;
};

enum Command {
    CMD_RECOMPARE = 1,
    CMD_CANCEL,
    CMD_SAVE,
    CMD_SAVE_LEFT,
    CMD_SAVE_RIGHT,
    CMD_QUIT,
    CMD_UNDO,
    CMD_REDO,
    CMD_CUT,
    CMD_COPY,
    CMD_PASTE,
    CMD_SELECT_ALL,
    CMD_FIND,
    CMD_FIND_NEXT,
    CMD_FIND_PREV,
    CMD_GOTO,
    CMD_NEXT_DIFF,
    CMD_PREV_DIFF,
    CMD_FIRST_DIFF,
    CMD_LAST_DIFF,
    CMD_COPY_RIGHT,
    CMD_COPY_LEFT,
    CMD_COPY_ALL_RIGHT,
    CMD_COPY_ALL_LEFT,
    CMD_DELETE_LEFT,
    CMD_DELETE_RIGHT,
    CMD_LINE_NUMBERS,
    CMD_WHITESPACE,
    CMD_SPACE_NONE,
    CMD_SPACE_TRAILING,
    CMD_SPACE_CHANGE,
    CMD_SPACE_ALL,
    CMD_IGNORE_CASE,
    CMD_IGNORE_BLANK,
    CMD_MYERS,
    CMD_HISTOGRAM,
    CMD_SETTINGS,
    CMD_ABOUT
};

class App;

/* Who opened a file window (the directory window): told when a side is
 * saved and when the window is closed (it then deletes the App and its
 * shell, after the event). */
class AppHost {
public:
    virtual ~AppHost() {}
    virtual void file_saved(App* a, int side) = 0;
    virtual void file_closed(App* a) = 0;
};

/* One pane's view of the row map (tg::RowSource). */
class PaneRows : public tg::RowSource {
public:
    PaneRows() : app_(0), side_(0) {}
    void set(App* a, int side)
    {
        app_ = a;
        side_ = side;
    }
    long rows() const;
    void row(long r, tg::RowInfo* out) const;
    long row_of(long line) const;

private:
    App* app_;
    int side_;
};

/* Both documents' lines, for the row map and comparing again. */
class DocLines : public RowLines {
public:
    DocLines() { d_[0] = d_[1] = 0; }
    void set(int side, const te::Document* d) { d_[side] = d; }
    void get(int side, long from, long n, tv::Line* out) const;

private:
    const te::Document* d_[2];
};

class App : public Win {
public:
    App(Widget top, const AppOptions& o);
    ~App();
    void set_host(AppHost* h) { host_ = h; }
    const char* path(int side) const { return side_[side].path.c_str(); }
    /* Before the window closes: unsaved changes saved or let go; false
     * if the user cancels. */
    bool ask_saves();

    /* Compare two files. */
    void compare(const char* left, const char* right);
    void realized();
    void command(int cmd);
    void look_changed();

    /* Callbacks */
    void key(int side, TwGridCallbackStruct* cb);
    void pointer(int side, TwGridCallbackStruct* cb);
    void resized(int side, TwGridCallbackStruct* cb);
    void focused(int side, bool in);
    void scrolled(int value);
    void message();
    void draw_overview();
    void overview_click(int y);
    void draw_strip();
    void strip_click(int x, int y, bool shift);
    void strip_pointer(int x, int y, unsigned state, bool inside);
    void set_shift(bool on);
    void watch();
    Boolean convert(Atom sel, Atom target, Atom* type, XtPointer* value, unsigned long* length,
                    int* format);
    void lost(Atom sel);
    void got_paste(Widget w, Atom sel, Atom type, XtPointer value, unsigned long length,
                   int format, bool second_try);

    /* For PaneRows. */
    const RowMap& map() const { return *map_; }
    void row_info(int side, long r, tg::RowInfo* out);

private:
    /* One side: its document and its file. */
    struct Side {
        te::Document* doc;
        Job* reader;        /* the job whose thread still reads doc's text */
        ttr::Str path;
        Stamp disk;         /* the file as read or saved */
        Stamp asked;        /* a change on disk the user was told of */
        int err;
        bool read;          /* read from its file at least once */
        unsigned long version;  /* doc's version the comparison under way saw */
    };
    /* The order of undo steps over both documents. */
    struct Step {
        int side;
        unsigned long id;
    };

    void build();
    void size_strip();
    void make_menus();
    void apply_colors();
    void start(bool load_left, bool load_right);
    void loaded(Job* j);
    void done(Job* j);
    void retire(Job* j);
    void unretire(Job* j);
    void set_doc(int side, te::Document* d, Job* reader);
    void new_view(int side);
    void set_top(long top);
    void follow(int side);
    void go_hunk(long h);
    void cursor_to_row(int side, long row);
    void after_move();
    void update_all();
    void update_status();
    void update_headers();
    void update_scrollbar();
    void overview_build();
    void recompare();
    void save_settings();
    void set_flags(unsigned clear, unsigned set);
    void sync_toggles();
    long page() const;
    te::Pos pos_at(int side, int col, int row) const;
    Time now() const;

    /* Editing */
    bool editable(int side) const;
    void before_edit(int side);
    void after_edit(int side);
    void edited(int side);
    void forget_steps(int side);
    void undo(bool redo);
    void copy_hunk(long h, int to);
    void copy_all(int to);
    void delete_hunk(long h, int side);
    bool strip_hit(int x, int y, long* hunk, int* side) const;
    bool strip_button(long h, int side) const;
    void clamp_cursor(int side);
    bool save(int side);
    void reload(int side);
    void own_clipboard(Time t);
    void request_paste(Atom sel, Time t);
    int ask(const char* text, const char* ok, const char* other, const char* cancel);
    bool ask_text(const char* title, const char* label, const char* initial, ttr::Str* out);
    void find(bool forward);
    void goto_line();
    void tell(const char* text);

    Widget top_;
    AppHost* host_;
    XtInputId input_;
    XtIntervalId watch_;
    Widget form_, bar_, hdr_[2], over_, grid_[2], strip_, scroll_, status_;
    Widget t_numbers_, t_space_, t_sp_[4], t_case_, t_blank_, t_myers_, t_hist_;
    AppOptions opt_;
    th::Scheme scheme_;
    tg::EditSource src_[2];
    PaneRows rows_[2];
    DocLines lines_;
    Side side_[2];
    te::View* view_[2];
    te::Syntax* syn_[2];
    RowMap plain_;
    RowMap diff_;
    RowMap spare_;      /* the map after an edit is built here, then swapped */
    const RowMap* map_;
    Job* next_;         /* the comparison waited for */
    Job** retired_;     /* others still running, freed when they end */
    int nretired_, cap_retired_;
    bool comparing_;
    bool overwrite_;            /* Insert: typing overwrites */
    bool cancelled_;
    bool binary_, same_;
    long differ_at_;
    bool exact_;
    double seconds_;
    Step* undo_;
    long nundo_, cap_undo_;
    Step* redo_;
    long nredo_, cap_redo_;
    int pipe_[2];
    long row_top_;
    int focus_;
    long cur_hunk_;
    bool selecting_;
    bool in_scroll_update_;
    bool jump_first_;   /* at the first difference when the comparison is done */
    unsigned long edit_version_;    /* before_edit(): the document's version */
    ttr::Str hdr_text_[2];
    ttr::Str find_text_;
    int cell_w_, cell_h_;
    char* clipboard_;
    size_t clipboard_len_;
    ClipAtoms atoms_;
    /* Overview bar: per pixel row, the kind of difference (0: none). */
    unsigned char* over_kind_;
    int over_h_;
    bool over_valid_;
    GC gc_;
    unsigned long px_[9];
    StripPixels spx_;
    bool shift_;            /* Shift is down: the strip's buttons delete */
    long hover_hunk_;       /* the strip's button under the pointer */
    int hover_side_;
    /* Changed bytes of the rows on screen (row % k_spans). */
    struct Spans {
        long row;
        long n[2];
        long cap[2];
        tv::Span* s[2];
    };
    enum { k_spans = 256 };
    Spans spans_[k_spans];
    tv::LineDiff linediff_;

    App(const App&);
    App& operator=(const App&);
};

ttr::Str settings_path();

} /* namespace ttrm */

#endif
