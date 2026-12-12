/*
 * src/ttrm/dirwin.h - ttrm's window for two directories (ttrm/DESIGN.md
 * section 6): one tree of the names on both sides with their sizes,
 * dates and status, filled while worker threads read and compare. The
 * rows are drawn on a TwGrid from the tree itself, in CellList's look;
 * CellList keeps a copy of every row's text, which a hundred thousand
 * rows changing while they are compared cannot afford. A file pair
 * opens in a file window of its own (App); files and folders are
 * copied and deleted through tf's jobs.
 */
#ifndef TTRM_DIRWIN_H
#define TTRM_DIRWIN_H

#include "app.h"
#include "dirscan.h"

#include "../../tw/tw.h"

namespace tf {
class Job;
}

namespace ttrm {

struct DirViewOptions {
    bool show[ST_COUNT];    /* rows of each status shown */
};

class DirWin : public Win, public tw::Source, public AppHost {
public:
    DirWin(Widget top, const AppOptions& o, const DirOptions& d, const DirViewOptions& v);
    ~DirWin();

    void compare(const char* left, const char* right);
    void realized();
    void command(int cmd);
    void look_changed();

    /* Callbacks */
    void key(TwGridCallbackStruct* cb);
    void pointer(TwGridCallbackStruct* cb);
    void resized(int cols, int rows);
    void focused(bool in);
    void scrolled(int value);
    void message();
    void tick();
    void reap();

    /* AppHost */
    void file_saved(App* a, int side);
    void file_closed(App* a);

    /* tw::Source */
    int cols() const { return cols_; }
    int rows() const { return grid_rows_; }
    bool held() const { return false; }
    bool full_damage() const { return dirty_; }
    int scroll_count() const { return 0; }
    void scroll(int, int*, int*, int*) const {}
    bool row_dirty(int y, int* lo, int* hi) const;
    void cells(int y, int lo, int hi, tw::CellData* out) const;
    int cluster(int, int, uint32_t*, int) const { return 0; }
    tw::LineAttr line_attr(int) const { return tw::LINE_SINGLE; }
    tw::Cursor cursor() const;
    uint32_t background() const { return colors_[C_TEXT_BG]; }
    uint32_t cursor_color() const { return colors_[C_TEXT]; }
    void frame_done() { dirty_ = false; }

private:
    enum {
        C_TEXT, C_TEXT_BG, C_SEL, C_SEL_BG, C_HEAD, C_HEAD_BG, C_LINES, C_DIM,
        C_CHANGED_BG, C_ADDED_BG, C_REMOVED_BG, C_ERROR, C_INACTIVE_BG, C_COUNT
    };
    /* A file window opened from here, and the pair it shows. */
    struct Opened {
        App* app;
        Widget shell;
        ttr::Str rel;
    };

    void build();
    void make_menus();
    void sync_toggles();
    void apply_colors();
    void start();
    void rebuild();
    void walk(int node, int depth);
    void add_row(int node, int depth);
    void damage();
    void update_scrollbar();
    void update_status();
    void urge_visible();
    void schedule_tick();
    void select_row(int r);
    void select_node(int node);
    void make_visible(int r);
    int visible_rows() const;
    int row_at(int y) const;
    int column_x(int c) const;
    int selected_node() const;
    void toggle(int r);
    void open_all(int node, bool on);
    void activate(int r);
    void open_pair(int node);
    int next_node(int i) const;
    int prev_node(int i) const;
    bool is_difference(int i) const;
    void go_difference(bool forward);
    void copy_to(int to);
    void remove_side(int side);
    bool run_job(tf::Job& job, const char* verb);
    void set_method(int m);
    void set_flags(unsigned clear, unsigned set);
    void save_settings();
    void row_text(int node, int col, char* out, size_t cap, uint32_t* fg) const;
    void status_text(int node, char* out, size_t cap) const;

    Widget form_, bar_, hdr_[2], grid_, scroll_, status_;
    Widget t_show_[ST_COUNT], t_method_[3], t_sp_[4], t_case_, t_blank_, t_links_, t_sort_;
    AppOptions opt_;
    DirOptions dopt_;
    DirViewOptions vopt_;
    uint32_t colors_[C_COUNT];
    ttr::Str root_[2];
    DirCompare* dc_;
    int pipe_[2];
    XtInputId input_;
    XtIntervalId tick_;
    bool structure_;        /* rows came or went since the last rebuild */
    bool changed_;          /* statuses changed */
    /* The rows shown: their nodes and depths. */
    int* rows_;
    unsigned char* depth_;
    int nrows_, cap_rows_;
    int sel_, top_;
    int cols_, grid_rows_;
    bool dirty_, focused_;
    Time last_click_;
    int last_click_row_;
    /* Kept over Compare Again: what was open and selected. */
    ttr::Str* reopen_;
    int nreopen_;
    ttr::Str reselect_;
    Opened* opened_;
    int nopened_, cap_opened_;
    App** dying_;
    int ndying_;

    DirWin(const DirWin&);
    DirWin& operator=(const DirWin&);
};

void save_dir_settings(const DirOptions& d, const DirViewOptions& v);

} /* namespace ttrm */

#endif
