/*
 * src/ttrm/merge.h - ttrm's window for a three-way merge (ttrm/DESIGN.md
 * section 5.3): Left | Merged | Right, and the base as a fourth pane on
 * request. The merged text starts as the base with the changes that do
 * not conflict applied (tv's diff3, E4); each conflict is resolved by
 * taking the left's lines, the right's, or both in either order, or by
 * editing the merged text. Only the merged text is edited. Saving it
 * writes the conflicts still left between git's diff3 markers.
 *
 * The rows: the merged text is compared with each of the others (three
 * RowMaps, kept up to date after each edit by E8), and Map3 puts them on
 * one row axis.
 */
#ifndef TTRM_MERGE_H
#define TTRM_MERGE_H

#include "app.h"
#include "look.h"
#include "map3.h"
#include "ui.h"

namespace ttrm {

/* Commands of the merge window (others are App's CMD_*). */
enum {
    M_NEXT_CONFLICT = 2000,
    M_PREV_CONFLICT,
    M_TAKE_LEFT,
    M_TAKE_RIGHT,
    M_TAKE_LEFT_RIGHT,
    M_TAKE_RIGHT_LEFT,
    M_SHOW_BASE,
    M_AUTO_MERGE
};

class MergeWin;

/* One pane's rows (tg::RowSource). */
class MergeRows : public tg::RowSource {
public:
    MergeRows() : w_(0), pane_(0) {}
    void set(MergeWin* w, int pane)
    {
        w_ = w;
        pane_ = pane;
    }
    long rows() const;
    void row(long r, tg::RowInfo* out) const;
    long row_of(long line) const;

private:
    MergeWin* w_;
    int pane_;
};

class MergeWin : public Win {
public:
    MergeWin(Widget top, const AppOptions& o, bool auto_merge, bool show_base);
    ~MergeWin();

    /* Merge left and right, from their common base, into output. git:
     * as git's mergetool (the exit status says whether the output was
     * saved with no conflicts left). */
    void merge(const char* left, const char* base, const char* right, const char* output,
               bool git);
    /* What follows the conflict markers for left, base and right (by
     * default their paths). */
    void set_labels(const char* left, const char* base, const char* right);
    void realized();
    void command(int cmd);
    void look_changed();

    /* Callbacks */
    void key(int pane, TwGridCallbackStruct* cb);
    void pointer(int pane, TwGridCallbackStruct* cb);
    void resized(int pane, TwGridCallbackStruct* cb);
    void focused(int pane, bool in);
    void scrolled(int value);
    void draw_overview();
    void overview_click(int y);
    void draw_strip(int k);
    void strip_click(int k, int x, int y, bool shift);
    void strip_pointer(int k, int x, int y, bool inside);
    Boolean convert(Atom sel, Atom target, Atom* type, XtPointer* value, unsigned long* length,
                    int* format);
    void lost(Atom sel);
    void got_paste(Widget w, Atom sel, Atom type, XtPointer value, unsigned long length,
                   int format, bool second_try);

    /* For MergeRows. */
    const Map3& map() const { return map_; }
    void row_info(int pane, long r, tg::RowInfo* out);

private:
    void build();
    void make_menus();
    void layout();
    void apply_colors();
    long strip_hit(int k, int x, int y) const;
    bool load();
    void start_over();
    void new_view(int pane);
    bool full_map(int pane);
    void rebuild();
    void classify();
    void edited();
    void before_edit();
    void after_edit();
    void take(long g, int from, bool then_other);
    void go_group(long g);
    long group_here() const;
    long step_group(long g, bool forward, bool conflicts_only) const;
    void set_top(long top);
    void follow(int pane);
    void cursor_to_row(int pane, long row);
    void after_move();
    void clamp_cursor(int pane);
    void update_all();
    void update_status();
    void update_headers();
    void update_scrollbar();
    void overview_build();
    void set_flags(unsigned clear, unsigned set);
    void sync_toggles();
    void save_settings();
    bool save();
    bool ask_saves();
    char* marked_text(size_t* n) const;
    void find(bool forward);
    void goto_line();
    void own_clipboard(Time t);
    void request_paste(Atom sel, Time t);
    long page() const;
    te::Pos pos_at(int pane, int col, int row) const;
    Time now() const;
    void band(int k, long g, long first, int y[2][2]) const;
    void invalidate();

    Widget top_;
    Widget form_, bar_, hdr_[P_COUNT], over_, grid_[P_COUNT], strip_[2], scroll_, status_;
    Widget t_numbers_, t_space_, t_sp_[4], t_case_, t_myers_, t_hist_, t_base_, t_auto_;
    AppOptions opt_;
    bool auto_merge_;
    bool overwrite_;            /* Insert: typing overwrites */
    bool show_base_;
    bool git_;
    th::Scheme scheme_;
    tg::EditSource src_[P_COUNT];
    MergeRows rows_[P_COUNT];
    te::Document* doc_[P_COUNT];
    te::View* view_[P_COUNT];
    te::Syntax* syn_[P_COUNT];
    ttr::Str path_[P_COUNT];
    ttr::Str label_[P_COUNT];
    int err_[P_COUNT];
    /* Each other against the merged text (LEFT: the other). */
    RowMap rm_[P_COUNT];
    RowMap spare_;
    DocLines dl_[P_COUNT];
    Map3 map_;
    unsigned char* conflict_;   /* per group: a conflict */
    long cap_conflict_;
    long nconflicts_;
    long first_conflicts_;      /* conflicts when the merge was made */
    bool saved_;                /* saved at least once */
    bool clean_;                /* ... and last with no conflicts left */
    Stamp disk_;
    long row_top_;
    int focus_;
    long cur_group_;
    bool selecting_;
    bool in_scroll_update_;
    unsigned long edit_version_;
    ttr::Str hdr_text_[P_COUNT];
    ttr::Str find_text_;
    int cell_w_, cell_h_;
    char* clipboard_;
    size_t clipboard_len_;
    ClipAtoms atoms_;
    unsigned char* over_kind_;
    int over_h_;
    bool over_valid_;
    GC gc_;
    unsigned long px_[10];
    StripPixels spx_;
    int hover_strip_;       /* the strip's button under the pointer: its strip, */
    long hover_group_;      /* and its group (-1: none) */
    /* Changed bytes of the rows on screen, per (row, pane). */
    struct Spans {
        long key;
        long n, cap;
        tv::Span* s;
    };
    enum { k_spans = 512 };
    Spans spans_[k_spans];
    tv::LineDiff linediff_;

    MergeWin(const MergeWin&);
    MergeWin& operator=(const MergeWin&);
};

} /* namespace ttrm */

#endif
