/*
 * te/diff.h - which lines of one document differ from another's: the
 * hunks of a line diff (Myers' O(ND) algorithm), and replacing a run of
 * lines with lines of another document. ttrcode uses them to show and
 * review what its agent changed. Builds with MIPSpro 7.4 and
 * g++ -std=c++98 -pedantic.
 */
#ifndef TE_DIFF_H
#define TE_DIFF_H

#include "document.h"

namespace te {

/* Lines a .. a+an-1 of the old text became lines b .. b+bn-1 of the
 * new. an == 0: lines were added before old line a; bn == 0: lines were
 * taken out before new line b. */
struct Hunk {
    long a, an;
    long b, bn;
};

/* The hunks that turn 'from' into 'to', in order, as a malloc'd array
 * (null when there are none); *count of them. Equal lines between two
 * changes always separate them. A diff of more than 'limit' changed
 * lines is given as one hunk over everything between the equal start
 * and end (the work and memory grow with the square of the changes). */
Hunk* diff_lines(const Document& from, const Document& to, long* count, long limit = 1000);

/* Lines at .. at+n-1 of d become lines from .. from+count-1 of src, as
 * edits of d (they are undone like any others). Either run may be
 * empty. */
void replace_lines(Document& d, long at, long n, const Document& src, long from, long count);

} /* namespace te */

#endif
