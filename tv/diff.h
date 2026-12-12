/*
 * tv/diff.h - the differences between two versions of a text, or of any
 * two sequences (tv/DESIGN.md).
 *
 * Diff compares two sequences of ids (equal elements have equal ids)
 * with Myers' O(ND) algorithm in linear space, and gives the hunks that
 * turn the first into the second. For text, Interner gives lines their
 * ids (optionally ignoring white space), split_lines() cuts a text into
 * lines, and unified() writes a diff as "diff -u" does.
 *
 * Builds with MIPSpro 7.4 and g++ -std=c++98 -pedantic; no STL, no
 * exceptions, nothing but the C library.
 */
#ifndef TV_DIFF_H
#define TV_DIFF_H

#include <stddef.h>

namespace tv {

/* Elements a .. a+an-1 of the old sequence became elements b .. b+bn-1
 * of the new. an == 0: elements were added before old element a; bn ==
 * 0: elements were taken out before new element b. Hunks come in order,
 * and equal elements always lie between two of them. */
struct Hunk {
    long a, an;
    long b, bn;
};

/* A piece of text: a line, without its line end. */
struct Line {
    const char* s;
    size_t n;
};

/* What counts as the same line. */
enum {
    IGNORE_TRAILING_SPACE = 1,  /* blanks (and a CR) at the end of a line */
    IGNORE_SPACE_CHANGE = 2,    /* runs of blanks are one blank; and the above */
    IGNORE_ALL_SPACE = 4        /* blanks anywhere */
};

class Diff {
public:
    Diff();
    ~Diff();

    /* How hard to look before settling for a diff that is correct but
     * not the shortest: the number of steps (edits) the search of one
     * part may take; 0 is no limit. The default, 4096, keeps texts that
     * have little in common from taking long. */
    void set_max_cost(long c) { max_cost_ = c; }

    /* Compare n ids with m ids. The result replaces the last one. */
    void compare(const long* a, long n, const long* b, long m);
    /* blank_a, blank_b (either may be null): the elements a run of
     * additions or removals had better end with, where it could sit
     * higher or lower (blank lines). */
    void compare(const long* a, long n, const long* b, long m, const bool* blank_a,
                 const bool* blank_b);
    /* Lines, compared as flags say. */
    void compare_lines(const Line* a, long n, const Line* b, long m, unsigned flags = 0);

    long count() const { return count_; }
    const Hunk& operator[](long i) const { return hunks_[i]; }
    const Hunk* hunks() const { return hunks_; }
    /* The hunks as a malloc'd array (null when there are none), now the
     * caller's; the Diff is empty after. */
    Hunk* take(long* count);
    /* Every part was searched to the end: the diff is the shortest. */
    bool exact() const { return exact_; }
    /* Elements taken out and added, over all the hunks. */
    long deleted() const;
    long inserted() const;

private:
    Hunk* hunks_;
    long count_, cap_;
    long max_cost_;
    bool exact_;

    Diff(const Diff&);
    Diff& operator=(const Diff&);
};

/* Gives texts their ids: equal texts (as the flags say) get the same id,
 * from 0 up. It keeps the pointers it is given, not copies: the texts
 * must outlive it. */
class Interner {
public:
    explicit Interner(unsigned flags = 0);
    ~Interner();
    long id(const char* s, size_t n);
    /* An id no text has, and none will get. */
    long fresh() { return next_++; }
    long count() const { return next_; }
    /* The text is empty or blanks only. */
    static bool blank(const char* s, size_t n);

private:
    struct Slot {
        const char* s;
        size_t n;
        unsigned long hash;
        long id;
    };
    void grow();

    unsigned flags_;
    Slot* slots_;
    long cap_, used_, next_;

    Interner(const Interner&);
    Interner& operator=(const Interner&);
};

/* The lines of a text, without their line ends ("\n"; a CR before it
 * stays in the line). A line end at the very end does not start another
 * line: "a\nb\n" is two lines, as is "a\nb". *final_eol says whether the
 * last line had its line end (true for an empty text). The array is
 * malloc'd and points into the text. */
Line* split_lines(const char* text, size_t n, long* count, bool* final_eol);

struct UnifiedOptions {
    const char* old_name;   /* "--- old_name" and "+++ new_name" first; null: none */
    const char* new_name;
    int context;            /* unchanged lines around each change */
    long max_lines;         /* lines of changes to show at most; 0: all */
    unsigned flags;         /* IGNORE_* */

    UnifiedOptions() : old_name(0), new_name(0), context(3), max_lines(0), flags(0) {}
};

/* The difference between two texts as a unified diff ("@@ -1,3 +1,4
 * @@", then lines marked ' ', '-' and '+'), malloc'd, *len bytes; ""
 * when they are the same. */
char* unified(const char* a, size_t an, const char* b, size_t bn, const UnifiedOptions& o,
              size_t* len);

} /* namespace tv */

#endif
