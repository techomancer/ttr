/*
 * tg/editsource.h - a te::View seen as a tw::Source (tg/DESIGN.md,
 * ttrcode/DESIGN.md section 2): ttrcode's editor, and ttrm's panes.
 * Each frame lays out the visible rows (line number gutter, then the
 * view's cells), compares them with the last frame row by row, and turns
 * a change of the top line into a scroll record, so that typing redraws
 * a row and scrolling copies the window and draws only the new rows.
 */
#ifndef TG_EDITSOURCE_H
#define TG_EDITSOURCE_H

#include "../te/syntax.h"
#include "../te/view.h"
#include "../tv/diff.h"
#include "../tw/tw.h"

namespace tg {

struct EditColors {
    uint32_t text, background;
    uint32_t selected_text, selected_background;
    uint32_t gutter_text, gutter_background;
    uint32_t control;               /* ^X for control characters */
    uint32_t found_background;      /* the last search hit */
    uint32_t cursor;
    uint32_t syntax[te::SYN_COUNT];     /* text colour per class; [0] unused */
    uint32_t current_line;              /* background of the caret's line */
    uint32_t ruler;                     /* the column marker */
    uint32_t whitespace;                /* visible spaces and tabs */
};

/* How the editor looks beyond its colours (Tools > Options). */
/* What the debugger marks in the margin (the gutter's first cell), and
 * the agent's changes under review (its last cell). */
enum {
    MARK_BREAKPOINT = 1,    /* a red dot */
    MARK_CURRENT = 2,       /* where the program stopped: a yellow arrow, the line yellow */
    MARK_FRAME = 4,         /* a caller's line, chosen in Call Stack: a green arrow */
    MARK_ADDED = 8,         /* a line the agent added: green */
    MARK_CHANGED = 16,      /* a line the agent changed: blue */
    MARK_DELETED = 32       /* the agent took lines out above this one: red */
};

class LineMarks {
public:
    virtual ~LineMarks() {}
    /* MARK_* bits for a line (from 0) of the document v shows. */
    virtual int line_marks(const te::View* v, long line) const = 0;
};

/* Rows that are not the document's lines one for one: ttrm's panes,
 * where a row is a line of this side, or a filler opposite lines only
 * the other side has (ttrm/DESIGN.md section 5.1). */
enum RowKind {
    ROW_PLAIN = 0,      /* the same on both sides */
    ROW_CHANGED,        /* a line paired with a different one */
    ROW_ADDED,          /* a line only this side has, in green */
    ROW_REMOVED,        /* a line only this side has, in red (the old side) */
    ROW_FILLER,         /* no line: the other side has one here */
    ROW_IGNORED,        /* a change that does not count (filters): dimmed */
    ROW_CONFLICT,       /* in a conflict of a three-way merge, in orange */
    ROW_NONE            /* past the end */
};

struct RowInfo {
    long line;              /* the document's line; -1: none (a filler) */
    int kind;               /* RowKind */
    bool current;           /* in the current difference: a bar in the gutter */
    long nspans;            /* ROW_CHANGED: the changed bytes of the line */
    const tv::Span* spans;
};

class RowSource {
public:
    virtual ~RowSource() {}
    virtual long rows() const = 0;
    /* Row r (0 .. rows()-1). The spans stay valid until the next call. */
    virtual void row(long r, RowInfo* out) const = 0;
    /* The row of a document line; -1 when it has none. */
    virtual long row_of(long line) const = 0;
};

struct DiffColors {
    uint32_t changed, changed_text;     /* background of a changed line, and of its changed bytes */
    uint32_t added, removed;            /* background of a line only one side has */
    uint32_t filler;
    uint32_t ignored_text;
    uint32_t conflict;                  /* background of a line in a conflict */
    uint32_t current;                   /* the gutter bar of the current difference */
};

struct EditLook {
    bool highlight_line;        /* the caret's line in current_line */
    int ruler;                  /* a line left of this column (from 0); <= 0: none */
    tw::CursorStyle cursor;     /* bar, block, underline */
    bool blink;

    EditLook() : highlight_line(true), ruler(80), cursor(tw::CURSOR_BAR), blink(true) {}
};

class EditSource : public tw::Source {
public:
    EditSource();
    ~EditSource();

    /* The view to draw (0: an empty window). */
    void set_view(te::View* v);
    te::View* view() const { return v_; }
    void set_colors(const EditColors& c);
    void set_line_numbers(bool on);
    void set_look(const EditLook& l);
    /* 0: no marks. With marks there is a margin even without line
     * numbers. */
    void set_marks(const LineMarks* m);
    /* 0: the view's lines, one per row, scrolled by the view. Otherwise
     * rows come from rs and scroll by set_top(); the view still keeps
     * the cursor, the selection and the first column. */
    void set_rows(const RowSource* rs);
    void set_top(long row);
    long top() const;
    void set_diff_colors(const DiffColors& c);
    /* Show the caret (a pane without focus doesn't). */
    void set_cursor_visible(bool on);
    /* The grid is cols x rows cells; the view gets what the gutter leaves. */
    void set_size(int cols, int rows);
    /* The gutter to the line count now, and the view's width with it
     * (before the view follows the cursor: a wider gutter narrows it). */
    void sync_gutter();
    int gutter() const { return gutter_; }
    void redraw_all() { full_ = true; }

    /* tw::Source */
    void frame_begin();
    int cols() const { return cols_; }
    int rows() const { return rows_; }
    bool held() const { return false; }
    bool full_damage() const { return full_; }
    int scroll_count() const { return scroll_ ? 1 : 0; }
    void scroll(int i, int* top, int* bottom, int* count) const;
    bool row_dirty(int y, int* lo, int* hi) const;
    void cells(int y, int lo, int hi, tw::CellData* out) const;
    int cluster(int, int, uint32_t*, int) const { return 0; }
    tw::LineAttr line_attr(int) const { return tw::LINE_SINGLE; }
    tw::Cursor cursor() const;
    uint32_t background() const { return colors_.background; }
    uint32_t cursor_color() const { return colors_.cursor; }
    void frame_done();

private:
    void layout();
    int gutter_for(long lines) const;

    te::View* v_;
    const LineMarks* marks_;
    const RowSource* rs_;
    long top_row_;
    DiffColors diff_;
    bool show_cursor_;
    EditColors colors_;
    EditLook look_;
    bool numbers_;
    int cols_, rows_, gutter_;
    tw::CellData* cur_;         /* this frame, rows_ x cols_ */
    tw::CellData* prev_;        /* the last frame drawn */
    te::Cell* line_;
    int* lo_;
    int* hi_;
    bool full_;
    int scroll_;                /* rows moved up this frame */
    /* The last frame drawn. */
    bool prev_valid_;
    long prev_top_;
    int prev_left_, prev_gutter_;
    int prev_cx_, prev_cy_;     /* the caret's cell, -1: none */

    EditSource(const EditSource&);
    EditSource& operator=(const EditSource&);
};

} /* namespace tg */

#endif
