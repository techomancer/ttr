/*
 * src/ttrm/rediff.h - comparing again after an edit (ttrm/DESIGN.md,
 * E8 in section 3.5). An edit changes some lines of one side; the
 * region around them, widened on both sides to unchanged stretches of
 * at least 8 lines, is compared alone, and its hunks take the place of
 * the old ones there. A region past the budget is left as one hunk
 * (true, but not the shortest), for a whole comparison in a worker.
 */
#ifndef TTRM_REDIFF_H
#define TTRM_REDIFF_H

#include "compare.h"
#include "rowmap.h"

namespace ttrm {

/* Lines first .. old_end-1 of a side became lines first .. new_end-1. */
struct Edit {
    int side;
    long first, old_end, new_end;
};

/* The new hunks (malloc'd, null when none) and, with
 * IGNORE_BLANK_LINES, which are ignored (malloc'd, or null). m is the
 * map before the edit; lines gives both sides' lines after it. False
 * when the region was over the budget (in lines of both sides) and is
 * one hunk, or when memory ran out (then nothing is returned). reuse
 * says which of m's hunks the new list keeps, for RowMap::build(). */
bool rediff(const RowMap& m, const Edit& e, const RowLines& lines, const Options& o,
            long budget, tv::Hunk** hunks, unsigned char** ignored, long* count,
            bool* failed, Reuse* reuse);

} /* namespace ttrm */

#endif
