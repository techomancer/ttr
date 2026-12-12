#include "rediff.h"

#include <stdlib.h>
#include <string.h>

namespace ttrm {

namespace {

/* An unchanged stretch this long ends the region. */
const long k_anchor = 8;
/* Where differences are dense, the region stops growing after this
 * many lines on each side of the edit: any line between two hunks is a
 * place the old hunks can be cut. */
const long k_widen = 200;

/* A hunk's lines on one side. */
long start(const tv::Hunk& h, int side)
{
    return side == LEFT ? h.a : h.b;
}

long count(const tv::Hunk& h, int side)
{
    return side == LEFT ? h.an : h.bn;
}

long end(const tv::Hunk& h, int side)
{
    return start(h, side) + count(h, side);
}

/* Line i of side s and line j of side t are the same bytes. */
bool same_line(const RowLines& lines, int s, long i, int t, long j)
{
    tv::Line x, y;
    lines.get(s, i, 1, &x);
    lines.get(t, j, 1, &y);
    return x.n == y.n && memcmp(x.s, y.s, x.n) == 0;
}

} /* namespace */

bool rediff(const RowMap& m, const Edit& e, const RowLines& lines, const Options& o,
            long budget, tv::Hunk** hunks, unsigned char** ignored, long* count_out,
            bool* failed, Reuse* reuse)
{
    *hunks = 0;
    *ignored = 0;
    *count_out = 0;
    *failed = false;
    const int s = e.side, t = 1 - e.side;
    const long nh = m.is_plain() ? 0 : m.hunks();
    const long delta = e.new_end - e.old_end;
    long x0 = e.first, x1 = e.old_end;

    /* The hunks the edit touches, or is next to, on its side. */
    long lo = 0, hi = nh;
    while (lo < hi) {
        long mid = lo + (hi - lo) / 2;
        if (end(m.hunk(mid), s) < x0)
            lo = mid + 1;
        else
            hi = mid;
    }
    long first = lo;
    lo = first;
    hi = nh;
    while (lo < hi) {
        long mid = lo + (hi - lo) / 2;
        if (start(m.hunk(mid), s) <= x1)
            lo = mid + 1;
        else
            hi = mid;
    }
    long last = lo;     /* hunks first .. last-1 */
    long rs = x0, re = x1;
    if (first < last) {
        if (start(m.hunk(first), s) < rs)
            rs = start(m.hunk(first), s);
        if (end(m.hunk(last - 1), s) > re)
            re = end(m.hunk(last - 1), s);
    }
    /* Widen to unchanged stretches of k_anchor lines, and take up to
     * k_anchor of their lines too. */
    for (;;) {
        long prev_end = first > 0 ? end(m.hunk(first - 1), s) : 0;
        if (first == 0 || rs - prev_end >= k_anchor || x0 - rs > k_widen)
            break;
        first--;
        if (start(m.hunk(first), s) < rs)
            rs = start(m.hunk(first), s);
    }
    long prev_end = first > 0 ? end(m.hunk(first - 1), s) : 0;
    rs -= rs - prev_end < k_anchor ? rs - prev_end : k_anchor;
    const long n_old = m.lines(s);
    for (;;) {
        long next = last < nh ? start(m.hunk(last), s) : n_old;
        if (last == nh || next - re >= k_anchor || re - x1 > k_widen)
            break;
        if (end(m.hunk(last), s) > re)
            re = end(m.hunk(last), s);
        last++;
    }
    long next = last < nh ? start(m.hunk(last), s) : n_old;
    re += next - re < k_anchor ? next - re : k_anchor;
    /* The other side's lines line up with this side's outside hunks. */
    long off0 = first > 0 ? end(m.hunk(first - 1), t) - end(m.hunk(first - 1), s) : 0;
    long off1 = last > 0 ? end(m.hunk(last - 1), t) - end(m.hunk(last - 1), s) : 0;
    long rt = rs + off0, rte = re + off1;
    /* The region after the edit. */
    long sn = re + delta - rs, tn = rte - rt;
    if (sn < 0 || tn < 0) {
        *failed = true;
        return false;
    }

    /* Past the budget, the lines alike to the byte at both ends of the
     * region are left out of it first: after copying every difference
     * across, nothing may be left. */
    if (sn + tn > budget) {
        long p = 0;
        while (p < sn && p < tn && same_line(lines, s, rs + p, t, rt + p))
            p++;
        rs += p;
        rt += p;
        sn -= p;
        tn -= p;
        long q = 0;
        while (q < sn && q < tn && same_line(lines, s, rs + sn - 1 - q, t, rt + tn - 1 - q))
            q++;
        sn -= q;
        tn -= q;
    }

    tv::Hunk* mid = 0;
    unsigned char* mid_ign = 0;
    long nmid = 0;
    bool over = sn + tn > budget;
    if (over) {
        if (sn > 0 || tn > 0) {
            mid = (tv::Hunk*)malloc(sizeof(tv::Hunk));
            if (!mid) {
                *failed = true;
                return false;
            }
            mid->a = s == LEFT ? rs : rt;
            mid->an = s == LEFT ? sn : tn;
            mid->b = s == LEFT ? rt : rs;
            mid->bn = s == LEFT ? tn : sn;
            nmid = 1;
        }
    } else if (sn > 0 || tn > 0) {
        long a0 = s == LEFT ? rs : rt, an = s == LEFT ? sn : tn;
        long b0 = s == LEFT ? rt : rs, bn = s == LEFT ? tn : sn;
        tv::Line* la = (tv::Line*)malloc((size_t)(an > 0 ? an : 1) * sizeof(tv::Line));
        tv::Line* lb = (tv::Line*)malloc((size_t)(bn > 0 ? bn : 1) * sizeof(tv::Line));
        if (!la || !lb) {
            free(la);
            free(lb);
            *failed = true;
            return false;
        }
        lines.get(LEFT, a0, an, la);
        lines.get(RIGHT, b0, bn, lb);
        tv::Diff d;
        d.set_algorithm(o.algorithm);
        d.compare_lines(la, an, lb, bn, o.flags);
        free(la);
        free(lb);
        nmid = d.count();
        if (nmid > 0) {
            if (o.flags & tv::IGNORE_BLANK_LINES) {
                mid_ign = (unsigned char*)malloc((size_t)nmid);
                for (long i = 0; mid_ign && i < nmid; i++)
                    mid_ign[i] = d.ignored(i) ? 1 : 0;
            }
            mid = d.take(&nmid);
            for (long i = 0; mid && i < nmid; i++) {
                mid[i].a += a0;
                mid[i].b += b0;
            }
            if (!mid || ((o.flags & tv::IGNORE_BLANK_LINES) && !mid_ign)) {
                free(mid);
                free(mid_ign);
                *failed = true;
                return false;
            }
        }
    }

    /* Hunks before the region, the region's, and the ones after it moved
     * by the lines the edit added or took out. */
    long n = first + nmid + (nh - last);
    reuse->old = &m;
    reuse->first = first;
    reuse->count = nmid;
    reuse->last = last;
    reuse->side = s;
    reuse->delta = delta;
    if (n == 0) {
        free(mid);
        free(mid_ign);
        return !over;
    }
    tv::Hunk* out = (tv::Hunk*)malloc((size_t)n * sizeof(tv::Hunk));
    bool want_ign = (o.flags & tv::IGNORE_BLANK_LINES) != 0;
    unsigned char* ign = want_ign ? (unsigned char*)malloc((size_t)n) : 0;
    if (!out || (want_ign && !ign)) {
        free(out);
        free(ign);
        free(mid);
        free(mid_ign);
        *failed = true;
        return false;
    }
    long k = 0;
    for (long i = 0; i < first; i++, k++) {
        out[k] = m.hunk(i);
        if (ign)
            ign[k] = m.ignored(i) ? 1 : 0;
    }
    for (long i = 0; i < nmid; i++, k++) {
        out[k] = mid[i];
        if (ign)
            ign[k] = mid_ign ? mid_ign[i] : 0;
    }
    for (long i = last; i < nh; i++, k++) {
        out[k] = m.hunk(i);
        if (s == LEFT)
            out[k].a += delta;
        else
            out[k].b += delta;
        if (ign)
            ign[k] = m.ignored(i) ? 1 : 0;
    }
    free(mid);
    free(mid_ign);
    *hunks = out;
    *ignored = ign;
    *count_out = n;
    return !over;
}

} /* namespace ttrm */
