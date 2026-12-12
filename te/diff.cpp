/*
 * te/diff.cpp - documents' line diffs, through tv (te/diff.h), and
 * replacing lines.
 */
#include "diff.h"

#include <stdlib.h>
#include <string.h>

namespace te {

namespace {

/* The lines' text joined by line ends. */
char* join(const Document& d, long from, long count, size_t* n)
{
    size_t len = 0;
    long i;
    for (i = 0; i < count; i++)
        len += d.length(from + i) + 1;
    char* s = (char*)malloc(len + 1);
    size_t at = 0;
    for (i = 0; i < count; i++) {
        memcpy(s + at, d.line(from + i), d.length(from + i));
        at += d.length(from + i);
        if (i + 1 < count)
            s[at++] = '\n';
    }
    s[at] = 0;
    *n = at;
    return s;
}

tv::Line* lines_of(const Document& d)
{
    tv::Line* l = (tv::Line*)malloc(sizeof(tv::Line) * (size_t)d.lines());
    for (long i = 0; i < d.lines(); i++) {
        l[i].s = d.line(i);
        l[i].n = d.length(i);
    }
    return l;
}

} /* namespace */

Hunk* diff_lines(const Document& from, const Document& to, long* count)
{
    tv::Line* a = lines_of(from);
    tv::Line* b = lines_of(to);
    tv::Diff d;
    d.compare_lines(a, from.lines(), b, to.lines());
    free(a);
    free(b);
    return d.take(count);
}

void replace_lines(Document& d, long at, long n, const Document& src, long from, long count)
{
    size_t len = 0;
    char* t = count > 0 ? join(src, from, count, &len) : 0;
    if (n > 0 && count > 0) {
        Pos a(at, 0), b(at + n - 1, d.length(at + n - 1));
        d.erase(a, b);
        d.insert(a, t, len);
    } else if (count > 0) {
        if (at < d.lines()) {
            d.insert(Pos(at, 0), "\n", 1);
            d.insert(Pos(at, 0), t, len);
        } else {
            Pos e = d.insert(d.end(), "\n", 1);
            d.insert(e, t, len);
        }
    } else if (n > 0) {
        if (at + n < d.lines())
            d.erase(Pos(at, 0), Pos(at + n, 0));
        else if (at > 0)
            d.erase(Pos(at - 1, d.length(at - 1)), d.end());
        else
            d.erase(Pos(0, 0), d.end());
    }
    free(t);
}

} /* namespace te */
