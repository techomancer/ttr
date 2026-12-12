/*
 * src/ttrm/map3.h - the rows of a three-way merge (ttrm/DESIGN.md
 * section 5.3). The merged text is compared with each of the others
 * (left, right, base), each comparison a RowMap with the other as LEFT
 * and the merged text as RIGHT. Map3 lays the three maps on one row
 * axis: a merged line is one row, and the lines an other has where the
 * merged text has none go side by side in rows before it.
 *
 * Where all three maps are equal, rows are worked out (as RowMap's
 * runs); elsewhere they are listed. A group is a stretch of listed rows:
 * the merged text differs from at least one other there. Its size
 * follows the differences, not the files.
 */
#ifndef TTRM_MAP3_H
#define TTRM_MAP3_H

#include "rowmap.h"

namespace ttrm {

/* The panes of a merge window. */
enum { P_LEFT = 0, P_MERGED = 1, P_RIGHT = 2, P_BASE = 3, P_COUNT = 4 };

/* A group's flags: where the merged text differs from an other. */
enum { G_LEFT = 1, G_RIGHT = 2, G_BASE = 4 };

class Map3 {
public:
    Map3();
    ~Map3();

    /* m[P_LEFT], m[P_RIGHT], m[P_BASE]: each other against the merged
     * text (m[P_MERGED] is not used). They must agree on the merged
     * text's line count. False when memory ran out (then empty). */
    bool build(const RowMap* const* m);

    long rows() const { return rows_; }
    /* The line of a pane on a row; -1: none (a filler). */
    long line(int pane, long row) const;
    /* The row of a pane's line; -1 when out of range. */
    long row_of(int pane, long line) const;
    /* The lines of a pane. */
    long lines(int pane) const { return n_[pane]; }
    /* G_* flags of a row: the others whose map has a hunk on it. */
    unsigned flags(long row) const;

    long groups() const { return ng_; }
    long group_row(long g) const;
    long group_rows(long g) const;
    unsigned group_flags(long g) const;
    /* The lines of a pane in group g: first .. first+count-1 (count may
     * be 0; first is then where they would be). */
    void group_lines(long g, int pane, long* first, long* count) const;
    /* The group a row is in; -1 for rows equal everywhere. */
    long group_at(long row) const;
    /* The first group that ends at or after a row. */
    long group_from(long row) const;

private:
    struct Seg {
        long row, n;
        long first[P_COUNT];    /* each pane's first line in it (or the next line) */
        long count[P_COUNT];    /* each pane's lines in it */
        long off;               /* listed: its rows in rl_ (P_COUNT per row) and rf_; -1: equal */
        long loff[P_COUNT];     /* listed: its lines' rows in lr_[pane] */
        long group;             /* listed: its group; -1 */
        unsigned flags;         /* listed: G_* of its rows together */
    };
    long seg_of_row(long row) const;
    long seg_of_line(int pane, long line) const;
    bool add_seg(const Seg& s);
    bool add_row(const long* l, unsigned f);
    void clear();

    Seg* segs_;
    long nsegs_, cap_segs_;
    long* rl_;              /* listed rows: P_COUNT lines each */
    unsigned char* rf_;     /* listed rows: G_* flags */
    long nrl_, cap_rl_;
    long* lr_[P_COUNT];     /* listed lines: their rows */
    long nlr_[P_COUNT], cap_lr_[P_COUNT];
    long* gseg_;            /* per group: its segment */
    long ng_, cap_g_;
    long rows_;
    long n_[P_COUNT];

    Map3(const Map3&);
    Map3& operator=(const Map3&);
};

} /* namespace ttrm */

#endif
