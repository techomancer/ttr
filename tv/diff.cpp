/*
 * tv/diff.cpp - Myers' diff in linear space (tv/diff.h).
 *
 * compare_part() takes the equal elements off both ends of a part, and
 * finds where the middle of a shortest edit script crosses the part (the
 * "middle snake": a search from the start and one from the end, a step
 * each in turn, until they meet). The two halves on either side of it
 * are parts of their own. Memory: the two searches' furthest points, one
 * per diagonal, and a flag per element; time O((N+M)D).
 *
 * Before the search, elements that occur only on one side are set
 * aside: they are changes whatever the search finds, and no shortest
 * script is lost without them (GNU diff does the same). A text with many
 * changed lines then leaves little for the search. A part whose search
 * still goes past the cost limit is split where the search got furthest,
 * and both halves are compared on: correct, each change still its own
 * hunk, only perhaps not the shortest.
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
 * its middle. Past max_cost steps, a point where a good path crosses
 * instead (and s.exact is cleared); false only if there is none but a
 * corner. The ends must differ (compare_part() takes equal ones off),
 * which keeps the point away from both corners. */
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
            break;
    }
    /* Too costly: split where one of the searches got furthest from its
     * corner (x + y), as GNU diff does. */
    long fbest = -1, fx = 0, bbest = LONG_MAX, bx = 0;
    for (d = fmax; d >= fmin; d -= 2) {
        long x = fd[d] < xlim ? fd[d] : xlim;
        long y = x - d;
        if (y > ylim) {
            x = ylim + d;
            y = ylim;
        }
        if (x + y > fbest) {
            fbest = x + y;
            fx = x;
        }
    }
    for (d = bmax; d >= bmin; d -= 2) {
        long x = bd[d] > xoff ? bd[d] : xoff;
        long y = x - d;
        if (y < yoff) {
            x = yoff + d;
            y = yoff;
        }
        if (x + y < bbest) {
            bbest = x + y;
            bx = x;
        }
    }
    if ((xlim + ylim) - bbest < fbest - (xoff + yoff)) {
        *xm = fx;
        *ym = fbest - fx;
    } else {
        *xm = bx;
        *ym = bbest - bx;
    }
    s.exact = false;
    /* A corner would split nothing. */
    return !((*xm == xoff && *ym == yoff) || (*xm == xlim && *ym == ylim));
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

/* Histogram diff, as git's xhistogram: in each region, the run of equal
 * elements around the rarest element both sides have (on a's side; at
 * most k_max_chain times) is kept, and the regions before and after it
 * are compared the same way. A region whose common elements are all too
 * frequent is left to Myers; one with none in common is all changed.
 * Ids lie in [lo, lo + range). Regions wait on a stack, not in
 * recursion: the depth can be the number of elements. If the work grows
 * out of proportion (a region peeled one element at a time), the rest is
 * left to Myers. */
const long k_max_chain = 64;

struct Region {
    long x0, x1, y0, y1;
};

void histogram(Search& s, long n, long m, long lo, size_t range)
{
    const long* a = s.a;
    const long* b = s.b;
    long* cnt = (long*)calloc(range, sizeof(long));
    long* head = (long*)malloc(sizeof(long) * range);
    long* next = (long*)malloc(sizeof(long) * (size_t)(n + 1));
    long cap = 64, top = 0;
    Region* st = (Region*)malloc(sizeof(Region) * (size_t)cap);
    long work = 0, budget = 40 * (n + m) + 1000000;
    long i, j;
    st[top].x0 = 0;
    st[top].x1 = n;
    st[top].y0 = 0;
    st[top].y1 = m;
    top++;
    while (top > 0) {
        Region r = st[--top];
        while (r.x0 < r.x1 && r.y0 < r.y1 && a[r.x0] == b[r.y0]) {
            r.x0++;
            r.y0++;
        }
        while (r.x0 < r.x1 && r.y0 < r.y1 && a[r.x1 - 1] == b[r.y1 - 1]) {
            r.x1--;
            r.y1--;
        }
        if (r.x0 == r.x1 || r.y0 == r.y1 || work > budget) {
            compare_part(s, r.x0, r.x1, r.y0, r.y1);
            continue;
        }
        work += (r.x1 - r.x0) + (r.y1 - r.y0);
        for (i = r.x1 - 1; i >= r.x0; i--) {
            long id = a[i] - lo;
            next[i] = cnt[id] ? head[id] : -1;
            head[id] = i;
            cnt[id]++;
        }
        long bx = 0, by = 0, blen = 0, bcnt = k_max_chain + 1;
        bool common = false;
        for (j = r.y0; j < r.y1;) {
            long c = cnt[b[j] - lo];
            long next_j = j + 1;
            if (c)
                common = true;
            if (c && c <= k_max_chain) {
                for (i = head[b[j] - lo]; i >= 0; i = next[i]) {
                    long as = i, bs = j, ae = i + 1, be = j + 1, rc = c;
                    while (as > r.x0 && bs > r.y0 && a[as - 1] == b[bs - 1]) {
                        as--;
                        bs--;
                        if (cnt[a[as] - lo] < rc)
                            rc = cnt[a[as] - lo];
                    }
                    while (ae < r.x1 && be < r.y1 && a[ae] == b[be]) {
                        if (cnt[a[ae] - lo] < rc)
                            rc = cnt[a[ae] - lo];
                        ae++;
                        be++;
                    }
                    work += ae - as;
                    if (be > next_j)
                        next_j = be;
                    if (ae - as > blen || rc < bcnt) {
                        bx = as;
                        by = bs;
                        blen = ae - as;
                        bcnt = rc;
                    }
                }
            }
            j = next_j;
        }
        for (i = r.x0; i < r.x1; i++)
            cnt[a[i] - lo] = 0;
        if (!blen) {
            if (common) {
                compare_part(s, r.x0, r.x1, r.y0, r.y1);
            } else {
                for (i = r.x0; i < r.x1; i++)
                    s.del[i] = true;
                for (i = r.y0; i < r.y1; i++)
                    s.ins[i] = true;
            }
            continue;
        }
        if (top + 2 > cap) {
            cap *= 2;
            st = (Region*)realloc(st, sizeof(Region) * (size_t)cap);
        }
        /* After the run, then before it (taken first). */
        st[top].x0 = bx + blen;
        st[top].x1 = r.x1;
        st[top].y0 = by + blen;
        st[top].y1 = r.y1;
        top++;
        st[top].x0 = r.x0;
        st[top].x1 = bx;
        st[top].y0 = r.y0;
        st[top].y1 = by;
        top++;
    }
    free(st);
    free(next);
    free(head);
    free(cnt);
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

Diff::Diff()
    : hunks_(0), ignored_(0), filter_(0), filter_ctx_(0), count_(0), cap_(0), max_cost_(-1),
      algorithm_(MYERS), exact_(true)
{
}

Diff::~Diff()
{
    free(hunks_);
    free(ignored_);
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
    free(ignored_);
    ignored_ = 0;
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
    if (count_ && ((flags & IGNORE_BLANK_LINES) || filter_)) {
        bool blanks = (flags & IGNORE_BLANK_LINES) != 0;
        long k;
        ignored_ = (unsigned char*)malloc((size_t)count_);
        for (k = 0; k < count_; k++) {
            const Hunk& h = hunks_[k];
            bool ign = true;
            for (i = h.a; ign && i < h.a + h.an; i++)
                ign = (blanks && ba[i]) || (filter_ && filter_(a[i].s, a[i].n, filter_ctx_));
            for (i = h.b; ign && i < h.b + h.bn; i++)
                ign = (blanks && bb[i]) || (filter_ && filter_(b[i].s, b[i].n, filter_ctx_));
            ignored_[k] = ign;
        }
    }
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
    free(ignored_);
    ignored_ = 0;
    long i;
    bool* del = (bool*)calloc((size_t)n + 1, sizeof(bool));
    bool* ins = (bool*)calloc((size_t)m + 1, sizeof(bool));

    /* Set aside the elements the other side does not have; ra, rb (and
     * where they came from, xa, xb) are the rest. */
    long *ra = 0, *rb = 0, *xa = 0, *xb = 0;
    long rn = n, rm = m;
    const long* sa = a;
    const long* sb = b;
    long lo = LONG_MAX, hi = LONG_MIN;
    size_t range = 0;       /* ids are close together: lo .. lo + range - 1 */
    for (i = 0; i < n; i++) {
        if (a[i] < lo) lo = a[i];
        if (a[i] > hi) hi = a[i];
    }
    for (i = 0; i < m; i++) {
        if (b[i] < lo) lo = b[i];
        if (b[i] > hi) hi = b[i];
    }
    /* Ids the caller spread far apart are not counted (lines' ids are
     * 0 up). */
    if (n && m && (unsigned long)hi - (unsigned long)lo < (unsigned long)(2 * (n + m) + 1024)) {
        range = (size_t)((unsigned long)hi - (unsigned long)lo) + 1;
        unsigned char* in = (unsigned char*)calloc(range, 1); /* 1: in a, 2: in b */
        for (i = 0; i < n; i++)
            in[a[i] - lo] |= 1;
        for (i = 0; i < m; i++)
            in[b[i] - lo] |= 2;
        rn = rm = 0;
        for (i = 0; i < n; i++)
            if (in[a[i] - lo] == 3)
                rn++;
        for (i = 0; i < m; i++)
            if (in[b[i] - lo] == 3)
                rm++;
        if (rn < n || rm < m) {
            ra = (long*)malloc(sizeof(long) * (size_t)(rn + 1));
            xa = (long*)malloc(sizeof(long) * (size_t)(rn + 1));
            rb = (long*)malloc(sizeof(long) * (size_t)(rm + 1));
            xb = (long*)malloc(sizeof(long) * (size_t)(rm + 1));
            rn = rm = 0;
            for (i = 0; i < n; i++) {
                if (in[a[i] - lo] == 3) {
                    ra[rn] = a[i];
                    xa[rn++] = i;
                } else {
                    del[i] = true;
                }
            }
            for (i = 0; i < m; i++) {
                if (in[b[i] - lo] == 3) {
                    rb[rm] = b[i];
                    xb[rm++] = i;
                } else {
                    ins[i] = true;
                }
            }
            sa = ra;
            sb = rb;
        }
        free(in);
    }

    Search s;
    s.a = sa;
    s.b = sb;
    s.max_cost = max_cost_;
    if (max_cost_ < 0) {
        long r = 1;
        while (r * r < rn + rm + 3)
            r++;
        s.max_cost = r < 256 ? 256 : r;
    }
    s.exact = true;
    s.del = xa ? (bool*)calloc((size_t)rn + 1, sizeof(bool)) : del;
    s.ins = xb ? (bool*)calloc((size_t)rm + 1, sizeof(bool)) : ins;
    /* Diagonals -rm-1 .. rn+1. */
    long* fd = (long*)malloc(sizeof(long) * (size_t)(rn + rm + 3));
    long* bd = (long*)malloc(sizeof(long) * (size_t)(rn + rm + 3));
    s.fd = fd + rm + 1;
    s.bd = bd + rm + 1;
    if (algorithm_ == HISTOGRAM && range)
        histogram(s, rn, rm, lo, range);
    else
        compare_part(s, 0, rn, 0, rm);
    exact_ = s.exact;
    free(fd);
    free(bd);
    if (xa) {
        for (i = 0; i < rn; i++)
            if (s.del[i])
                del[xa[i]] = true;
        for (i = 0; i < rm; i++)
            if (s.ins[i])
                ins[xb[i]] = true;
        free(s.del);
        free(s.ins);
        free(ra);
        free(rb);
        free(xa);
        free(xb);
    }

    /* The kept elements pair up in order; what lies between two pairs is
     * a hunk. */
    long x = 0, y = 0;
    while (x < n || y < m) {
        if (x < n && y < m && !del[x] && !ins[y]) {
            x++;
            y++;
            continue;
        }
        Hunk k;
        k.a = x;
        k.b = y;
        while (x < n && del[x])
            x++;
        while (y < m && ins[y])
            y++;
        k.an = x - k.a;
        k.bn = y - k.b;
        if (count_ == cap_) {
            cap_ = cap_ ? cap_ * 2 : 16;
            hunks_ = (Hunk*)realloc(hunks_, sizeof(Hunk) * (size_t)cap_);
        }
        hunks_[count_++] = k;
    }
    free(del);
    free(ins);
    for (i = 0; i < count_; i++) {
        if (hunks_[i].an == 0)
            slide(hunks_, count_, i, b, m, blank_b);
        else if (hunks_[i].bn == 0)
            slide(hunks_, count_, i, a, n, blank_a);
    }
}

} /* namespace tv */
