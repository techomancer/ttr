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
    IGNORE_ALL_SPACE = 4,       /* blanks anywhere */
    IGNORE_CASE = 8,            /* A-Z as a-z */
    IGNORE_BLANK_LINES = 16     /* compare_lines(): a hunk of blank lines only
                                 * is ignored() (diff -B) */
};

/* A line the caller wants a change of ignored (Diff::set_filter): a
 * pattern it matches, say. */
typedef bool (*LineFilter)(const char* s, size_t n, void* ctx);

/* How to find the changes (Diff::set_algorithm). */
enum {
    MYERS = 0,      /* the shortest diff (or near it, past the cost limit) */
    HISTOGRAM = 1   /* git's: anchored on the rarest common lines, so code
                     * lines up by its functions rather than by braces;
                     * not always the shortest */
};

class Diff {
public:
    Diff();
    ~Diff();

    /* MYERS (the default) or HISTOGRAM. */
    void set_algorithm(int a) { algorithm_ = a; }
    /* compare_lines(): a hunk whose lines all pass the filter (or are
     * blank, with IGNORE_BLANK_LINES) is ignored(); null: none. */
    void set_filter(LineFilter f, void* ctx)
    {
        filter_ = f;
        filter_ctx_ = ctx;
    }

    /* How hard to look before settling for a diff that is correct but
     * not the shortest: the number of steps (edits) the search of one
     * part may take; 0 is no limit. The default, -1, is the square root
     * of the input's length, at least 256 (as git's): texts that have
     * little in common don't take long, even on an Indy. */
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
    /* Every part was searched to the end: the diff is the shortest
     * (with HISTOGRAM: no part went past the cost limit). */
    bool exact() const { return exact_; }
    /* Hunk i is only blank or filtered lines (compare_lines() with
     * IGNORE_BLANK_LINES or a filter): a viewer shows it dimmed and
     * does not count it. */
    bool ignored(long i) const { return ignored_ && ignored_[i]; }
    /* Elements taken out and added, over all the hunks. */
    long deleted() const;
    long inserted() const;

private:
    Hunk* hunks_;
    unsigned char* ignored_;    /* per hunk; null: none is */
    LineFilter filter_;
    void* filter_ctx_;
    long count_, cap_;
    long max_cost_;
    int algorithm_;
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

/* ---- inside changed lines (tv/inline.cpp) ---- */

/* Which old line of a changed block became which new one: for each of
 * the bn new lines, the old line it pairs with (0 .. an-1), or -1 when it
 * is new. Pairs keep their order (a later new line pairs with a later
 * old line), and only lines alike enough pair: by the character pairs
 * they share, ignoring blanks at the ends. Blocks over 300 x 300 lines
 * pair by position. malloc'd; null when bn is 0. */
long* pair_lines(const Line* a, long an, const Line* b, long bn);

/* Bytes [at, at + n) of a line. */
struct Span {
    size_t at, n;
};

/* What changed inside a pair of lines: spans of each, in order. The
 * lines are compared by words (letters, digits and '_', and bytes of
 * multibyte characters), runs of blanks, and single other characters;
 * each change is then narrowed to the bytes that differ, and changes
 * only a byte or two apart, with the bytes between, become one. When
 * more than half of a line changed, whole() is true and the spans are
 * the whole lines. flags: IGNORE_* (blanks they ignore are not marked). */
class LineDiff {
public:
    LineDiff();
    ~LineDiff();
    void compare(const char* a, size_t an, const char* b, size_t bn, unsigned flags = 0);
    long count_a() const { return na_; }
    long count_b() const { return nb_; }
    const Span& a(long i) const { return sa_[i]; }
    const Span& b(long i) const { return sb_[i]; }
    bool whole() const { return whole_; }

private:
    Span* sa_;
    Span* sb_;
    long na_, nb_, cap_a_, cap_b_;
    bool whole_;
    void add(bool side_b, size_t at, size_t n);

    LineDiff(const LineDiff&);
    LineDiff& operator=(const LineDiff&);
};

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
