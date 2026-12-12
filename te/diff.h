/*
 * te/diff.h - which lines of one document differ from another's (the
 * diff itself is tv's), and replacing a run of lines with lines of
 * another document. ttrcode uses them to show and
 * review what its agent changed. Builds with MIPSpro 7.4 and
 * g++ -std=c++98 -pedantic.
 */
#ifndef TE_DIFF_H
#define TE_DIFF_H

#include "document.h"
#include "../tv/diff.h"

namespace te {

/* A hunk of a line diff: tv's (tv/diff.h). */
typedef tv::Hunk Hunk;

/* The hunks that turn 'from' into 'to', by lines, as a malloc'd array
 * (null when there are none); *count of them. tv does the work; this
 * only gives it the documents' lines. */
Hunk* diff_lines(const Document& from, const Document& to, long* count);

/* Lines at .. at+n-1 of d become lines from .. from+count-1 of src, as
 * edits of d (they are undone like any others). Either run may be
 * empty. */
void replace_lines(Document& d, long at, long n, const Document& src, long from, long count);

} /* namespace te */

#endif
