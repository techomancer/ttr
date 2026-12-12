/*
 * tv/diff.cpp - Myers' diff in linear space (tv/diff.h).
 *
 * compare_part() takes the equal elements off both ends of a part, and
 * finds where the middle of a shortest edit script crosses the part (the
 * "middle snake": a search from the start and one from the end, a step
 * each in turn, until they meet). The two halves on either side of it
 * are parts of their own. Memory: the two searches' furthest points, one
 * per diagonal, and a flag per element; time O((N+M)D). A part whose
 * search goes past the cost limit is given as all taken out and all
 * added, which is correct, only longer.
 *
 * Then the hunks: an added or taken-out run that could sit a line up or
 * down (the same line before it as at its end) is moved down as far as
 * it goes, then back up to where it ends with a blank line, if there is
 * such a place: a new function comes out as the function and the blank
 * line after it, not as the end of the one before and the new one.
 */
#include "diff.h"

#include <limits.h>
#include <stdlib.h>
#include <string.h>

namespace tv {

namespace {

struct Search {
    const long* a;
    const long* b;
    long* fd;           /* furthest x forward, by diagonal x - y */
    long* bd;           /* and backward */
    bool* del;          /* a's elements taken out */
    bool* ins;          /* b's elements added */
    long max_cost;
    bool exact;
};

/* Where a shortest path through a[xoff..xlim) and b[yoff..ylim) crosses
 * its middle; false if that costs more than max_cost steps. The ends
 * must differ (compare_part() takes equal ones off), which keeps the
 * point away from both corners. */
bool middle(Search& s, long xoff, long xlim, long yoff, long ylim, long* xm, long* ym)
{
    const long* a = s.a;
    const long* b = s.b;
    long* fd = s.fd;
    long* bd = s.bd;
    long dmin = xoff - ylim, dmax = xlim - yoff;
    long fmid = xoff - yoff, bmid = xlim - ylim;
    long fmin = fmid, fmax = fmid, bmin = bmid, bmax = bmid;
    bool odd = ((fmid - bmid) & 1) != 0;
    long cost, d;
    fd[fmid] = xoff;
    bd[bmid] = xlim;
    for (cost = 1;; cost++) {
        /* A step forward on each diagonal in reach. */
        if (fmin > dmin)
            fd[--fmin - 1] = -1;
        else
            ++fmin;
        if (fmax < dmax)
            fd[++fmax + 1] = -1;
        else
            --fmax;
        for (d = fmax; d >= fmin; d -= 2) {
            long lo = fd[d - 1], hi = fd[d + 1];
            long x = lo >= hi ? lo + 1 : hi;
            long y = x - d;
            while (x < xlim && y < ylim && a[x] == b[y]) {
                x++;
                y++;
            }
            fd[d] = x;
            if (odd && bmin <= d && d <= bmax && bd[d] <= x) {
                *xm = x;
                *ym = y;
                return true;
            }
        }
        /* And back from the end. */
        if (bmin > dmin)
            bd[--bmin - 1] = LONG_MAX;
        else
            ++bmin;
        if (bmax < dmax)
            bd[++bmax + 1] = LONG_MAX;
        else
            --bmax;
        for (d = bmax; d >= bmin; d -= 2) {
            long lo = bd[d - 1], hi = bd[d + 1];
            long x = lo < hi ? lo : hi - 1;
            long y = x - d;
            while (x > xoff && y > yoff && a[x - 1] == b[y - 1]) {
                x--;
                y--;
            }
            bd[d] = x;
            if (!odd && fmin <= d && d <= fmax && x <= fd[d]) {
                *xm = x;
                *ym = y;
                return true;
            }
        }
        if (s.max_cost > 0 && cost >= s.max_cost)
            return false;
    }
}

void compare_part(Search& s, long xoff, long xlim, long yoff, long ylim)
{
    for (;;) {
        while (xoff < xlim && yoff < ylim && s.a[xoff] == s.b[yoff]) {
            xoff++;
            yoff++;
        }
        while (xoff < xlim && yoff < ylim && s.a[xlim - 1] == s.b[ylim - 1]) {
            xlim--;
            ylim--;
        }
        long i, xm, ym;
        if (xoff == xlim || yoff == ylim || !middle(s, xoff, xlim, yoff, ylim, &xm, &ym)) {
            if (xoff < xlim && yoff < ylim)
                s.exact = false;
            for (i = xoff; i < xlim; i++)
                s.del[i] = true;
            for (i = yoff; i < ylim; i++)
                s.ins[i] = true;
            return;
        }
        /* The first half by recursion (it has half the edits, so the
         * depth is the log of their number), the second in this loop. */
        compare_part(s, xoff, xm, yoff, ym);
        xoff = xm;
        yoff = ym;
    }
}

/* Move a pure run (added, or taken out) of hunk k along its sequence s
 * (b for an addition, a for a removal), as the comment at the top says. */
void slide(Hunk* h, long count, long k, const long* s, long len, const bool* blank)
{
    Hunk& x = h[k];
    bool added = x.an == 0;
    long* at = added ? &x.b : &x.a;
    long n = added ? x.bn : x.an;
    /* The equal lines this hunk may move into: up to the next hunk (one
     * equal line must stay between them), and down to the previous. */
    long next_a = k + 1 < count ? h[k + 1].a : 0x7fffffffL;
    long prev_end = k > 0 ? h[k - 1].a + h[k - 1].an : -1;
    long down = 0, up = 0;
    while (*at + n + down < len && s[*at + down] == s[*at + n + down] &&
           x.a + x.an + down + 2 <= next_a)
        down++;
    while (*at - up > 0 && s[*at - up - 1] == s[*at + n - up - 1] && x.a - up - 2 >= prev_end)
        up++;
    if (!down && !up)
        return;
    /* Lowest first; a place that ends with a blank line wins. */
    long best = down, p;
    if (blank)
        for (p = down; p >= -up; p--)
            if (blank[*at + p + n - 1]) {
                best = p;
                break;
            }
    x.a += best;
    x.b += best;
}

} /* namespace */

Diff::Diff() : hunks_(0), count_(0), cap_(0), max_cost_(4096), exact_(true) {}

Diff::~Diff()
{
    free(hunks_);
}

Hunk* Diff::take(long* count)
{
    Hunk* h = hunks_;
    *count = count_;
    if (!count_) {
        free(h);
        h = 0;
    }
    hunks_ = 0;
    count_ = cap_ = 0;
    return h;
}

long Diff::deleted() const
{
    long n = 0;
    for (long i = 0; i < count_; i++)
        n += hunks_[i].an;
    return n;
}

long Diff::inserted() const
{
    long n = 0;
    for (long i = 0; i < count_; i++)
        n += hunks_[i].bn;
    return n;
}

void Diff::compare(const long* a, long n, const long* b, long m)
{
    compare(a, n, b, m, 0, 0);
}

void Diff::compare_lines(const Line* a, long n, const Line* b, long m, unsigned flags)
{
    Interner in(flags);
    long* ia = (long*)malloc(sizeof(long) * (size_t)(n + 1));
    long* ib = (long*)malloc(sizeof(long) * (size_t)(m + 1));
    bool* ba = (bool*)malloc(sizeof(bool) * (size_t)(n + 1));
    bool* bb = (bool*)malloc(sizeof(bool) * (size_t)(m + 1));
    long i;
    for (i = 0; i < n; i++) {
        ia[i] = in.id(a[i].s, a[i].n);
        ba[i] = Interner::blank(a[i].s, a[i].n);
    }
    for (i = 0; i < m; i++) {
        ib[i] = in.id(b[i].s, b[i].n);
        bb[i] = Interner::blank(b[i].s, b[i].n);
    }
    compare(ia, n, ib, m, ba, bb);
    free(ia);
    free(ib);
    free(ba);
    free(bb);
}

void Diff::compare(const long* a, long n, const long* b, long m, const bool* blank_a,
                   const bool* blank_b)
{
    count_ = 0;
    exact_ = true;
    Search s;
    s.a = a;
    s.b = b;
    s.max_cost = max_cost_;
    s.exact = true;
    s.del = (bool*)calloc((size_t)n + 1, sizeof(bool));
    s.ins = (bool*)calloc((size_t)m + 1, sizeof(bool));
    /* Diagonals -m-1 .. n+1. */
    long* fd = (long*)malloc(sizeof(long) * (size_t)(n + m + 3));
    long* bd = (long*)malloc(sizeof(long) * (size_t)(n + m + 3));
    s.fd = fd + m + 1;
    s.bd = bd + m + 1;
    compare_part(s, 0, n, 0, m);
    exact_ = s.exact;
    free(fd);
    free(bd);

    /* The kept elements pair up in order; what lies between two pairs is
     * a hunk. */
    long x = 0, y = 0;
    while (x < n || y < m) {
        if (x < n && y < m && !s.del[x] && !s.ins[y]) {
            x++;
            y++;
            continue;
        }
        Hunk k;
        k.a = x;
        k.b = y;
        while (x < n && s.del[x])
            x++;
        while (y < m && s.ins[y])
            y++;
        k.an = x - k.a;
        k.bn = y - k.b;
        if (count_ == cap_) {
            cap_ = cap_ ? cap_ * 2 : 16;
            hunks_ = (Hunk*)realloc(hunks_, sizeof(Hunk) * (size_t)cap_);
        }
        hunks_[count_++] = k;
    }
    free(s.del);
    free(s.ins);
    for (long i = 0; i < count_; i++) {
        if (hunks_[i].an == 0)
            slide(hunks_, count_, i, b, m, blank_b);
        else if (hunks_[i].bn == 0)
            slide(hunks_, count_, i, a, n, blank_a);
    }
}

} /* namespace tv */
