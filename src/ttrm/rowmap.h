/*
 * src/ttrm/rowmap.h - the rows a two-way comparison shows
 * (ttrm/DESIGN.md section 5.1). Every pane draws from one RowMap, so
 * the panes scroll together by construction. A row is a line on both
 * sides, or a line on one side and a filler on the other.
 *
 * The map is kept as runs: one per stretch of equal lines, whose rows
 * are worked out, and one per hunk, whose rows are listed (a changed
 * block lines up the lines tv::pair_lines finds alike, and puts the
 * others side by side in order). Its size follows the differences, not
 * the files.
 */
#ifndef TTRM_ROWMAP_H
#define TTRM_ROWMAP_H

#include "../../tv/diff.h"

namespace ttrm {

enum { LEFT = 0, RIGHT = 1 };

/* Where build() reads the lines of a changed block, to pair them. */
class RowLines {
public:
    virtual ~RowLines() {}
    /* Lines from .. from+n-1 of a side. */
    virtual void get(int side, long from, long n, tv::Line* out) const = 0;
};

class RowMap;

/* Rows of another map that a build may copy (after an edit, E8): the
 * new hunks 0 .. first-1 are old's, then come count new ones, and then
 * old's from 'last' on, moved by delta lines on 'side'. Their rows are
 * copied instead of being laid out again. */
struct Reuse {
    const RowMap* old;
    long first, count, last;
    int side;
    long delta;
};

class RowMap {
public:
    RowMap();
    ~RowMap();

    /* The rows for na lines (left) and nb lines (right) and the hunks
     * between them. ignored: per hunk, or null. a and b: the lines, to
     * pair the lines of a changed block by how alike they are; null
     * pairs them by position. False when memory ran out (the map is
     * then plain()). */
    bool build(const tv::Hunk* h, long nh, const unsigned char* ignored, const tv::Line* a,
               long na, const tv::Line* b, long nb);
    /* The same, with the lines from src (null: pair by position). */
    bool build(const tv::Hunk* h, long nh, const unsigned char* ignored, const RowLines* src,
               long na, long nb, const Reuse* reuse = 0);
    void swap(RowMap& o);
    /* Before the comparison is done: row r is line r on both sides. */
    void plain(long na, long nb);
    bool is_plain() const { return plain_; }

    long rows() const { return rows_; }
    /* The lines of a side it was built for. */
    long lines(int side) const { return side == LEFT ? na_ : nb_; }
    /* The line of a side on a row; -1: a filler, or past that side's end. */
    long line(int side, long row) const;
    /* The row of a side's line; -1 when out of range. */
    long row_of(int side, long line) const;

    long hunks() const { return nh_; }
    const tv::Hunk& hunk(long i) const { return hunks_[i]; }
    bool ignored(long i) const { return has_ign_ && ign_[i]; }
    long hunk_row(long i) const;    /* its first row */
    long hunk_rows(long i) const;   /* how many (at least 1) */
    /* From an equal row: how many equal rows there are from it on (to
     * the next hunk or the end); 0 in a hunk or past the end. */
    long equal_rows(long row) const;
    /* The hunk a row is in; -1 for equal rows. */
    long hunk_at(long row) const;
    /* The first hunk (not ignored, unless all) at or after the row, and
     * the last one before it; -1 when there is none. */
    long next_hunk(long row) const;
    long prev_hunk(long row) const;
    /* Hunks that count (not ignored). */
    long counted() const { return counted_; }

private:
    struct Run {
        long row;       /* first row */
        long n;         /* rows */
        long a, b;      /* first line of each side */
        long an, bn;    /* lines of each side */
        long hunk;      /* -1: equal lines */
        long off;       /* hunks: where its rows start in pa_ and pb_ */
        long offa, offb;    /* ... and its lines' rows in ra_ and rb_ */
    };
    long run_of_row(long row) const;
    long run_of_line(int side, long line) const;
    void clear();
    void release();

    Run* runs_;
    long nruns_;
    tv::Hunk* hunks_;
    unsigned char* ign_;
    long nh_, counted_;
    long* pa_;          /* per hunk row: the left line, or -1 */
    long* pb_;
    long* ra_;          /* per hunk line: its row within the hunk */
    long* rb_;
    long* hrun_;        /* per hunk: its run */
    long rows_, na_, nb_;
    bool plain_;
    bool has_ign_;
    /* The arrays are kept from build to build (a map built after each
     * edit reuses its pages instead of faulting in fresh ones). */
    long cap_runs_, cap_hunks_, cap_hrun_, cap_ign_, cap_pa_, cap_pb_, cap_ra_, cap_rb_;

    RowMap(const RowMap&);
    RowMap& operator=(const RowMap&);
};

} /* namespace ttrm */

#endif
