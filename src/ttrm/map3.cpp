#include "map3.h"

#include <stdlib.h>
#include <string.h>

namespace ttrm {

namespace {

bool grow(void** p, long* cap, long need, size_t size)
{
    if (need <= *cap)
        return true;
    long c = *cap ? *cap * 2 : 64;
    while (c < need)
        c *= 2;
    void* q = realloc(*p, (size_t)c * size);
    if (!q)
        return false;
    *p = q;
    *cap = c;
    return true;
}

const int k_others[3] = { P_LEFT, P_RIGHT, P_BASE };
const unsigned k_bit[P_COUNT] = { G_LEFT, 0, G_RIGHT, G_BASE };

} /* namespace */

Map3::Map3()
    : segs_(0), nsegs_(0), cap_segs_(0), rl_(0), rf_(0), nrl_(0), cap_rl_(0), gseg_(0), ng_(0),
      cap_g_(0), rows_(0)
{
    for (int p = 0; p < P_COUNT; p++) {
        lr_[p] = 0;
        nlr_[p] = cap_lr_[p] = 0;
        n_[p] = 0;
    }
}

Map3::~Map3()
{
    free(segs_);
    free(rl_);
    free(rf_);
    for (int p = 0; p < P_COUNT; p++)
        free(lr_[p]);
    free(gseg_);
}

void Map3::clear()
{
    nsegs_ = nrl_ = ng_ = rows_ = 0;
    for (int p = 0; p < P_COUNT; p++)
        nlr_[p] = n_[p] = 0;
}

bool Map3::add_seg(const Seg& s)
{
    if (!grow((void**)&segs_, &cap_segs_, nsegs_ + 1, sizeof(Seg)))
        return false;
    segs_[nsegs_++] = s;
    return true;
}

/* A listed row, onto the last segment (a listed one). */
bool Map3::add_row(const long* l, unsigned f)
{
    long k = nrl_;
    if (!grow((void**)&rl_, &cap_rl_, (k + 1) * P_COUNT, sizeof(long)))
        return false;
    /* rf_ has a capacity of its own, kept equal to rl_'s in rows. */
    long cap_rf = cap_rl_ / P_COUNT;
    unsigned char* q = (unsigned char*)realloc(rf_, (size_t)cap_rf);
    if (!q)
        return false;
    rf_ = q;
    Seg& s = segs_[nsegs_ - 1];
    for (int p = 0; p < P_COUNT; p++) {
        rl_[k * P_COUNT + p] = l[p];
        if (l[p] < 0)
            continue;
        if (!grow((void**)&lr_[p], &cap_lr_[p], nlr_[p] + 1, sizeof(long)))
            return false;
        lr_[p][nlr_[p]++] = rows_;
        s.count[p]++;
        n_[p] = l[p] + 1;
    }
    rf_[k] = (unsigned char)f;
    nrl_++;
    s.n++;
    s.flags |= f;
    rows_++;
    return true;
}

bool Map3::build(const RowMap* const* m)
{
    clear();
    long nm = m[P_LEFT]->lines(RIGHT);
    long r[P_COUNT] = { 0, 0, 0, 0 };
    long ml = 0;            /* the next merged line */
    bool open = false;      /* the last segment is listed, and rows go on it */
    for (;;) {
        /* Equal everywhere from here: those rows at once. */
        if (ml < nm) {
            long k = nm - ml;
            bool eq = true;
            for (int i = 0; i < 3 && eq; i++) {
                const RowMap& x = *m[k_others[i]];
                long rx = r[k_others[i]];
                long e = x.line(RIGHT, rx) == ml ? x.equal_rows(rx) : 0;
                if (e == 0)
                    eq = false;
                else if (e < k)
                    k = e;
            }
            if (eq) {
                Seg s;
                s.row = rows_;
                s.n = k;
                s.off = -1;
                s.group = -1;
                s.flags = 0;
                for (int p = 0; p < P_COUNT; p++) {
                    s.first[p] = p == P_MERGED ? ml : m[p]->line(LEFT, r[p]);
                    s.count[p] = k;
                    s.loff[p] = 0;
                }
                if (!add_seg(s))
                    break;
                for (int i = 0; i < 3; i++)
                    r[k_others[i]] += k;
                ml += k;
                rows_ += k;
                for (int p = 0; p < P_COUNT; p++)
                    n_[p] = s.first[p] + k;
                open = false;
                continue;
            }
        }
        /* Rows of the others before the merged line (or past the last). */
        long g[P_COUNT] = { 0, 0, 0, 0 };
        long most = 0;
        for (int i = 0; i < 3; i++) {
            int p = k_others[i];
            const RowMap& x = *m[p];
            while (r[p] + g[p] < x.rows() && x.line(RIGHT, r[p] + g[p]) < 0)
                g[p]++;
            if (g[p] > most)
                most = g[p];
        }
        if (most == 0 && ml >= nm)
            break;
        if (!open) {
            Seg s;
            s.row = rows_;
            s.n = 0;
            s.off = nrl_;
            s.group = ng_;
            s.flags = 0;
            for (int p = 0; p < P_COUNT; p++) {
                s.first[p] = n_[p];
                s.count[p] = 0;
                s.loff[p] = nlr_[p];
            }
            if (!add_seg(s) || !grow((void**)&gseg_, &cap_g_, ng_ + 1, sizeof(long)))
                break;
            gseg_[ng_++] = nsegs_ - 1;
            open = true;
        }
        bool bad = false;
        for (long j = 0; j < most && !bad; j++) {
            long l[P_COUNT];
            unsigned f = 0;
            l[P_MERGED] = -1;
            for (int i = 0; i < 3; i++) {
                int p = k_others[i];
                l[p] = j < g[p] ? m[p]->line(LEFT, r[p] + j) : -1;
                if (j < g[p])
                    f |= k_bit[p];
            }
            bad = !add_row(l, f);
        }
        if (bad)
            break;
        for (int i = 0; i < 3; i++)
            r[k_others[i]] += g[k_others[i]];
        /* The merged line may now be equal everywhere. */
        if (most > 0)
            continue;
        /* The merged line's row. */
        long l[P_COUNT];
        unsigned f = 0;
        l[P_MERGED] = ml;
        for (int i = 0; i < 3; i++) {
            int p = k_others[i];
            l[p] = m[p]->line(LEFT, r[p]);
            if (m[p]->hunk_at(r[p]) >= 0)
                f |= k_bit[p];
            r[p]++;
        }
        if (!add_row(l, f))
            break;
        ml++;
    }
    bool ok = ml >= nm;
    for (int i = 0; i < 3 && ok; i++)
        if (r[k_others[i]] < m[k_others[i]]->rows())
            ok = false;
    if (!ok) {
        clear();
        return false;
    }
    for (int i = 0; i < 3; i++)
        n_[k_others[i]] = m[k_others[i]]->lines(LEFT);
    n_[P_MERGED] = nm;
    return true;
}

long Map3::seg_of_row(long row) const
{
    long lo = 0, hi = nsegs_ - 1;
    while (lo < hi) {
        long mid = lo + (hi - lo + 1) / 2;
        if (segs_[mid].row <= row)
            lo = mid;
        else
            hi = mid - 1;
    }
    return lo;
}

long Map3::seg_of_line(int pane, long line) const
{
    long lo = 0, hi = nsegs_ - 1;
    while (lo < hi) {
        long mid = lo + (hi - lo + 1) / 2;
        if (segs_[mid].first[pane] <= line)
            lo = mid;
        else
            hi = mid - 1;
    }
    return lo;
}

long Map3::line(int pane, long row) const
{
    if (row < 0 || row >= rows_)
        return -1;
    const Seg& s = segs_[seg_of_row(row)];
    long k = row - s.row;
    if (s.off < 0)
        return s.first[pane] + k;
    return rl_[(s.off + k) * P_COUNT + pane];
}

long Map3::row_of(int pane, long line) const
{
    if (line < 0 || line >= n_[pane] || nsegs_ == 0)
        return -1;
    const Seg& s = segs_[seg_of_line(pane, line)];
    long k = line - s.first[pane];
    if (k < 0 || k >= s.count[pane])
        return -1;
    if (s.off < 0)
        return s.row + k;
    return lr_[pane][s.loff[pane] + k];
}

unsigned Map3::flags(long row) const
{
    if (row < 0 || row >= rows_)
        return 0;
    const Seg& s = segs_[seg_of_row(row)];
    return s.off < 0 ? 0 : rf_[s.off + row - s.row];
}

long Map3::group_row(long g) const
{
    return segs_[gseg_[g]].row;
}

long Map3::group_rows(long g) const
{
    return segs_[gseg_[g]].n;
}

unsigned Map3::group_flags(long g) const
{
    return segs_[gseg_[g]].flags;
}

void Map3::group_lines(long g, int pane, long* first, long* count) const
{
    const Seg& s = segs_[gseg_[g]];
    *first = s.first[pane];
    *count = s.count[pane];
}

long Map3::group_at(long row) const
{
    if (row < 0 || row >= rows_)
        return -1;
    return segs_[seg_of_row(row)].group;
}

long Map3::group_from(long row) const
{
    long lo = 0, hi = ng_;
    while (lo < hi) {
        long mid = lo + (hi - lo) / 2;
        const Seg& s = segs_[gseg_[mid]];
        if (s.row + s.n <= row)
            lo = mid + 1;
        else
            hi = mid;
    }
    return lo;
}

} /* namespace ttrm */
