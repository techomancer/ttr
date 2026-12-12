/*
 * tv/merge.h - three-way comparison and merge, the diff3 algorithm
 * (ttrm/DESIGN.md section 3.4, E4).
 *
 * Left and right are both compared with their common base. The hunks of
 * the two comparisons are walked together in base order, and hunks
 * whose base ranges overlap or touch make one chunk, as GNU diff3 and
 * git do. A chunk was changed on the left only, on the right only, the
 * same way on both, or differently on both: a conflict.
 *
 * merge_text() writes the result: the base with every chunk applied,
 * and each conflict either left as the base had it, or between markers
 * in git's diff3 style or GNU diff3 -E's.
 *
 * Builds with MIPSpro 7.4 and g++ -std=c++98 -pedantic; no STL.
 */
#ifndef TV_MERGE_H
#define TV_MERGE_H

#include "diff.h"

namespace tv {

enum ChunkKind {
    CHUNK_LEFT,         /* changed on the left only */
    CHUNK_RIGHT,        /* changed on the right only */
    CHUNK_BOTH,         /* changed the same way on both sides */
    CHUNK_CONFLICT      /* changed differently on both sides */
};

/* Base lines base .. base+bn-1 are left lines left .. left+ln-1 and
 * right lines right .. right+rn-1. Between two chunks the three texts
 * are equal. */
struct Chunk {
    int kind;
    long base, bn;
    long left, ln;
    long right, rn;
};

/* Chunks from the hunks of base against left (hl: a is base, b is left)
 * and of base against right (hr). same(ctx, l, r, n): left lines l..
 * l+n-1 equal right lines r..r+n-1 (to tell CHUNK_BOTH from a conflict).
 * The chunks are malloc'd (null when none), now the caller's. */
typedef bool (*SameLines)(void* ctx, long l, long r, long n);
Chunk* merge_chunks(const Hunk* hl, long nl, const Hunk* hr, long nr, SameLines same,
                    void* ctx, long* count);

class Merge3 {
public:
    Merge3();
    ~Merge3();

    /* MYERS (the default) or HISTOGRAM, as Diff. */
    void set_algorithm(int a) { algorithm_ = a; }
    /* Diff::set_max_cost, for both comparisons. */
    void set_max_cost(long c) { max_cost_ = c; }

    /* Compare left and right with base; lines are the same as flags
     * say (IGNORE_BLANK_LINES is not used). False if memory ran out. */
    bool compare(const Line* base, long nb, const Line* left, long nl, const Line* right,
                 long nr, unsigned flags = 0);

    long count() const { return count_; }
    const Chunk& operator[](long i) const { return chunks_[i]; }
    const Chunk* chunks() const { return chunks_; }
    long conflicts() const;

private:
    Chunk* chunks_;
    long count_;
    long max_cost_;
    int algorithm_;

    Merge3(const Merge3&);
    Merge3& operator=(const Merge3&);
};

/* How merge_text() writes a conflict. */
enum {
    MARK_BASE,      /* not marked: the base's lines, as if nothing changed */
    MARK_GIT,       /* <<<<<<< left, left's lines, ||||||| base, base's lines,
                     * =======, right's lines, >>>>>>> right */
    MARK_GNU        /* as diff3 -m -E: no base part */
};

/* The merged text, each line ended with "\n" (malloc'd; null if memory
 * ran out). labels: what follows the markers (left, base, right). */
char* merge_text(const Chunk* c, long n, const Line* base, long nb, const Line* left,
                 const Line* right, int style, const char* const* labels, size_t* len);

} /* namespace tv */

#endif
