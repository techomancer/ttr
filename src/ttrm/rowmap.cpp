#include "rowmap.h"

#include <stdlib.h>
#include <string.h>

namespace ttrm {

RowMap::RowMap()
    : runs_(0), nruns_(0), hunks_(0), ign_(0), nh_(0), counted_(0), pa_(0), pb_(0), ra_(0),
      rb_(0), hrun_(0), rows_(0), na_(0), nb_(0), plain_(true), has_ign_(false), cap_runs_(0),
      cap_hunks_(0), cap_hrun_(0), cap_ign_(0), cap_pa_(0), cap_pb_(0), cap_ra_(0), cap_rb_(0)
{
}

RowMap::~RowMap()
{
    release();
}

void RowMap::release()
{
    free(runs_);
    free(hunks_);
    free(ign_);
    free(pa_);
    free(pb_);
    free(ra_);
    free(rb_);
    free(hrun_);
    runs_ = 0;
    hunks_ = 0;
    ign_ = 0;
    pa_ = pb_ = ra_ = rb_ = hrun_ = 0;
    cap_runs_ = cap_hunks_ = cap_hrun_ = cap_ign_ = cap_pa_ = cap_pb_ = cap_ra_ = cap_rb_ = 0;
    clear();
}

/* Empty, keeping the arrays. */
void RowMap::clear()
{
    nruns_ = nh_ = counted_ = 0;
    rows_ = na_ = nb_ = 0;
    plain_ = true;
    has_ign_ = false;
}

namespace {

/* Room for n elements; false when memory ran out. */
bool room(void** p, long* cap, long n, size_t size)
{
    if (n <= *cap && *p)
        return true;
    long c = n + n / 8 + 16;
    void* q = realloc(*p, (size_t)c * size);
    if (!q)
        return false;
    *p = q;
    *cap = c;
    return true;
}

} /* namespace */

void RowMap::plain(long na, long nb)
{
    clear();
    na_ = na;
    nb_ = nb;
    rows_ = na > nb ? na : nb;
}

namespace {

class ArrayLines : public RowLines {
public:
    ArrayLines(const tv::Line* a, const tv::Line* b) { l_[0] = a; l_[1] = b; }
    void get(int side, long from, long n, tv::Line* out) const
    {
        memcpy(out, l_[side] + from, (size_t)n * sizeof(tv::Line));
    }

private:
    const tv::Line* l_[2];
};

} /* namespace */

bool RowMap::build(const tv::Hunk* h, long nh, const unsigned char* ignored, const tv::Line* a,
                   long na, const tv::Line* b, long nb)
{
    ArrayLines src(a, b);
    return build(h, nh, ignored, a && b ? &src : 0, na, nb);
}

void RowMap::swap(RowMap& o)
{
    char t[sizeof(RowMap)];
    memcpy(t, (void*)this, sizeof(RowMap));
    memcpy((void*)this, (void*)&o, sizeof(RowMap));
    memcpy((void*)&o, t, sizeof(RowMap));
}

bool RowMap::build(const tv::Hunk* h, long nh, const unsigned char* ignored, const RowLines* src,
                   long na, long nb, const Reuse* reuse)
{
    clear();
    na_ = na;
    nb_ = nb;
    /* Rows of hunks: at most an + bn each. */
    long lines = 0, la = 0, lb = 0;
    for (long i = 0; i < nh; i++) {
        lines += h[i].an + h[i].bn;
        la += h[i].an;
        lb += h[i].bn;
    }
    long nr = 2 * nh + 1;
    bool ok = room((void**)&runs_, &cap_runs_, nr, sizeof(Run)) &&
              room((void**)&hunks_, &cap_hunks_, nh + 1, sizeof(tv::Hunk)) &&
              room((void**)&hrun_, &cap_hrun_, nh + 1, sizeof(long)) &&
              room((void**)&ign_, &cap_ign_, nh + 1, 1) &&
              room((void**)&pa_, &cap_pa_, lines + 1, sizeof(long)) &&
              room((void**)&pb_, &cap_pb_, lines + 1, sizeof(long)) &&
              room((void**)&ra_, &cap_ra_, la + 1, sizeof(long)) &&
              room((void**)&rb_, &cap_rb_, lb + 1, sizeof(long));
    if (!ok) {
        release();
        plain(na, nb);
        return false;
    }
    has_ign_ = ignored != 0 && nh > 0;
    if (nh > 0)
        memcpy(hunks_, h, (size_t)nh * sizeof(tv::Hunk));
    if (has_ign_)
        memcpy(ign_, ignored, (size_t)nh);
    nh_ = nh;
    /* The lines of one changed block at a time, to pair them. */
    tv::Line* ta = 0;
    tv::Line* tb = 0;
    long cap = 0;
    long row = 0, ea = 0, eb = 0, off = 0, offa = 0, offb = 0;
    for (long i = 0; i <= nh; i++) {
        /* The equal lines before hunk i (or after the last). */
        long a0 = i < nh ? h[i].a : na;
        if (a0 > ea) {
            Run& r = runs_[nruns_++];
            r.row = row;
            r.n = a0 - ea;
            r.a = ea;
            r.b = eb;
            r.an = r.bn = r.n;
            r.hunk = -1;
            r.off = r.offa = r.offb = 0;
            row += r.n;
            eb += r.n;
        }
        if (i == nh)
            break;
        const tv::Hunk& k = h[i];
        Run& r = runs_[nruns_];
        hrun_[i] = nruns_++;
        r.row = row;
        r.a = k.a;
        r.b = k.b;
        r.an = k.an;
        r.bn = k.bn;
        r.hunk = i;
        r.off = off;
        r.offa = offa;
        r.offb = offb;
        /* A hunk the old map has: its rows as they were. */
        long oj = -1, dl = 0;
        if (reuse && reuse->old && !reuse->old->plain_) {
            if (i < reuse->first) {
                oj = i;
            } else if (i >= reuse->first + reuse->count) {
                oj = i - reuse->first - reuse->count + reuse->last;
                dl = reuse->delta;
            }
            const RowMap& o = *reuse->old;
            if (oj >= o.nh_ || (oj >= 0 && (o.hunks_[oj].an != k.an || o.hunks_[oj].bn != k.bn)))
                oj = -1;
        }
        if (oj >= 0) {
            const RowMap& o = *reuse->old;
            const Run& q = o.runs_[o.hrun_[oj]];
            long da = reuse->side == LEFT ? dl : 0, db = reuse->side == LEFT ? 0 : dl;
            for (long t = 0; t < q.n; t++) {
                long x = o.pa_[q.off + t], y = o.pb_[q.off + t];
                pa_[off + t] = x >= 0 ? x + da : -1;
                pb_[off + t] = y >= 0 ? y + db : -1;
            }
            if (k.an > 0)
                memcpy(ra_ + offa, o.ra_ + q.offa, (size_t)k.an * sizeof(long));
            if (k.bn > 0)
                memcpy(rb_ + offb, o.rb_ + q.offb, (size_t)k.bn * sizeof(long));
            r.n = q.n;
            row += q.n;
            off += q.n;
            offa += k.an;
            offb += k.bn;
            ea = k.a + k.an;
            eb = k.b + k.bn;
            if (!has_ign_ || !ign_[i])
                counted_++;
            continue;
        }
        /* One line for one goes on one row either way. */
        long* pair = 0;
        if (src && k.an > 0 && k.bn > 0 && (k.an > 1 || k.bn > 1)) {
            long need = k.an > k.bn ? k.an : k.bn;
            if (need > cap) {
                free(ta);
                free(tb);
                ta = (tv::Line*)malloc((size_t)need * sizeof(tv::Line));
                tb = (tv::Line*)malloc((size_t)need * sizeof(tv::Line));
                cap = ta && tb ? need : 0;
            }
            if (cap) {
                src->get(LEFT, k.a, k.an, ta);
                src->get(RIGHT, k.b, k.bn, tb);
                pair = tv::pair_lines(ta, k.an, tb, k.bn);
            }
        }
        /* Walk the new lines; each pair ends a gap whose old and new
         * lines go side by side. */
        long oi = 0, nj = 0, n = 0;
        for (long j = 0; j <= k.bn; j++) {
            bool end = j == k.bn;
            long p = end ? k.an : pair ? pair[j] : -1;
            if (!end && p < 0)
                continue;
            if (!pair && !end)
                continue;
            /* The gap: old lines oi .. p-1, new lines nj .. j-1. */
            long go = p - oi, gn = j - nj;
            long g = go > gn ? go : gn;
            for (long t = 0; t < g; t++) {
                pa_[off + n] = t < go ? k.a + oi + t : -1;
                pb_[off + n] = t < gn ? k.b + nj + t : -1;
                if (t < go)
                    ra_[offa + oi + t] = n;
                if (t < gn)
                    rb_[offb + nj + t] = n;
                n++;
            }
            if (end)
                break;
            pa_[off + n] = k.a + p;
            pb_[off + n] = k.b + j;
            ra_[offa + p] = n;
            rb_[offb + j] = n;
            n++;
            oi = p + 1;
            nj = j + 1;
        }
        free(pair);
        r.n = n;
        row += n;
        off += n;
        offa += k.an;
        offb += k.bn;
        ea = k.a + k.an;
        eb = k.b + k.bn;
        if (!has_ign_ || !ign_[i])
            counted_++;
    }
    free(ta);
    free(tb);
    rows_ = row;
    plain_ = false;
    return true;
}

long RowMap::run_of_row(long row) const
{
    long lo = 0, hi = nruns_ - 1;
    while (lo < hi) {
        long mid = lo + (hi - lo + 1) / 2;
        if (runs_[mid].row <= row)
            lo = mid;
        else
            hi = mid - 1;
    }
    return lo;
}

long RowMap::run_of_line(int side, long line) const
{
    /* The last run that starts at or before the line on that side; runs
     * of no lines on that side (pure additions) start where the next
     * run starts, so prefer the later run of equal start. */
    long lo = 0, hi = nruns_ - 1;
    while (lo < hi) {
        long mid = lo + (hi - lo + 1) / 2;
        long s = side == LEFT ? runs_[mid].a : runs_[mid].b;
        if (s <= line)
            lo = mid;
        else
            hi = mid - 1;
    }
    /* Back over runs that hold no line of that side. */
    while (lo > 0 && (side == LEFT ? runs_[lo].an : runs_[lo].bn) == 0)
        lo--;
    return lo;
}

long RowMap::line(int side, long row) const
{
    if (row < 0 || row >= rows_)
        return -1;
    if (plain_)
        return row < (side == LEFT ? na_ : nb_) ? row : -1;
    const Run& r = runs_[run_of_row(row)];
    long k = row - r.row;
    if (r.hunk < 0)
        return (side == LEFT ? r.a : r.b) + k;
    return side == LEFT ? pa_[r.off + k] : pb_[r.off + k];
}

long RowMap::row_of(int side, long line) const
{
    long n = side == LEFT ? na_ : nb_;
    if (line < 0 || line >= n)
        return -1;
    if (plain_)
        return line;
    const Run& r = runs_[run_of_line(side, line)];
    long k = line - (side == LEFT ? r.a : r.b);
    if (k < 0 || k >= (side == LEFT ? r.an : r.bn))
        return -1;
    if (r.hunk < 0)
        return r.row + k;
    return r.row + (side == LEFT ? ra_[r.offa + k] : rb_[r.offb + k]);
}

long RowMap::equal_rows(long row) const
{
    if (row < 0 || row >= rows_ || plain_)
        return 0;
    const Run& r = runs_[run_of_row(row)];
    return r.hunk < 0 ? r.row + r.n - row : 0;
}

long RowMap::hunk_row(long i) const
{
    return runs_[hrun_[i]].row;
}

long RowMap::hunk_rows(long i) const
{
    long n = runs_[hrun_[i]].n;
    return n > 0 ? n : 1;
}

long RowMap::hunk_at(long row) const
{
    if (plain_ || nruns_ == 0 || row < 0 || row >= rows_)
        return -1;
    return runs_[run_of_row(row)].hunk;
}

long RowMap::next_hunk(long row) const
{
    if (plain_)
        return -1;
    /* The first hunk whose first row is at or after the row. */
    long lo = 0, hi = nh_;
    while (lo < hi) {
        long mid = lo + (hi - lo) / 2;
        if (hunk_row(mid) < row)
            lo = mid + 1;
        else
            hi = mid;
    }
    for (long i = lo; i < nh_; i++)
        if (!ignored(i) || counted_ == 0)
            return i;
    return -1;
}

long RowMap::prev_hunk(long row) const
{
    if (plain_)
        return -1;
    long lo = 0, hi = nh_;
    while (lo < hi) {
        long mid = lo + (hi - lo) / 2;
        if (hunk_row(mid) < row)
            lo = mid + 1;
        else
            hi = mid;
    }
    for (long i = lo - 1; i >= 0; i--)
        if (!ignored(i) || counted_ == 0)
            return i;
    return -1;
}

} /* namespace ttrm */
