#include "merge.h"

#include <stdlib.h>
#include <string.h>

namespace tv {

namespace {

struct Ids {
    const long* l;
    const long* r;
};

bool same_ids(void* ctx, long l, long r, long n)
{
    const Ids* ids = (const Ids*)ctx;
    for (long i = 0; i < n; i++)
        if (ids->l[l + i] != ids->r[r + i])
            return false;
    return true;
}

/* A growing text. */
struct Out {
    char* s;
    size_t n, cap;
    bool bad;
    Out() : s(0), n(0), cap(0), bad(false) {}
    void add(const char* p, size_t k)
    {
        if (bad)
            return;
        if (n + k + 1 > cap) {
            size_t c = cap ? cap * 2 : 4096;
            while (c < n + k + 1)
                c *= 2;
            char* q = (char*)realloc(s, c);
            if (!q) {
                bad = true;
                return;
            }
            s = q;
            cap = c;
        }
        memcpy(s + n, p, k);
        n += k;
        s[n] = 0;
    }
    void line(const Line& l)
    {
        add(l.s, l.n);
        add("\n", 1);
    }
    void lines(const Line* v, long from, long k)
    {
        for (long i = 0; i < k; i++)
            line(v[from + i]);
    }
    void marker(const char* m, const char* label)
    {
        add(m, strlen(m));
        if (label && *label) {
            add(" ", 1);
            add(label, strlen(label));
        }
        add("\n", 1);
    }
};

} /* namespace */

Chunk* merge_chunks(const Hunk* hl, long nl, const Hunk* hr, long nr, SameLines same,
                    void* ctx, long* count)
{
    *count = 0;
    Chunk* out = (Chunk*)malloc((size_t)(nl + nr > 0 ? nl + nr : 1) * sizeof(Chunk));
    if (!out)
        return 0;
    long i = 0, j = 0, n = 0;
    long dl = 0, dr = 0;    /* left (right) line minus base line, before the chunk */
    while (i < nl || j < nr) {
        /* The chunk starts with the hunk that starts first in the base. */
        long b0 = i < nl && (j >= nr || hl[i].a <= hr[j].a) ? hl[i].a : hr[j].a;
        long b1 = b0;
        long ddl = 0, ddr = 0;
        bool on_l = false, on_r = false;
        bool more = true;
        while (more) {
            more = false;
            /* Hunks that overlap or touch the chunk so far join it. */
            if (i < nl && hl[i].a <= b1) {
                if (hl[i].a + hl[i].an > b1)
                    b1 = hl[i].a + hl[i].an;
                ddl += hl[i].bn - hl[i].an;
                on_l = true;
                i++;
                more = true;
            }
            if (j < nr && hr[j].a <= b1) {
                if (hr[j].a + hr[j].an > b1)
                    b1 = hr[j].a + hr[j].an;
                ddr += hr[j].bn - hr[j].an;
                on_r = true;
                j++;
                more = true;
            }
        }
        Chunk& c = out[n++];
        c.base = b0;
        c.bn = b1 - b0;
        c.left = b0 + dl;
        c.ln = b1 - b0 + ddl;
        c.right = b0 + dr;
        c.rn = b1 - b0 + ddr;
        dl += ddl;
        dr += ddr;
        if (on_l && on_r)
            c.kind = c.ln == c.rn && same(ctx, c.left, c.right, c.ln) ? CHUNK_BOTH : CHUNK_CONFLICT;
        else
            c.kind = on_l ? CHUNK_LEFT : CHUNK_RIGHT;
    }
    if (!n) {
        free(out);
        out = 0;
    }
    *count = n;
    return out;
}

Merge3::Merge3() : chunks_(0), count_(0), max_cost_(-1), algorithm_(MYERS) {}

Merge3::~Merge3()
{
    free(chunks_);
}

long Merge3::conflicts() const
{
    long k = 0;
    for (long i = 0; i < count_; i++)
        if (chunks_[i].kind == CHUNK_CONFLICT)
            k++;
    return k;
}

bool Merge3::compare(const Line* base, long nb, const Line* left, long nl, const Line* right,
                     long nr, unsigned flags)
{
    free(chunks_);
    chunks_ = 0;
    count_ = 0;
    /* One interner for all three, so equal lines have one id everywhere. */
    Interner in(flags & ~(unsigned)IGNORE_BLANK_LINES);
    long* ib = (long*)malloc((size_t)(nb + 1) * sizeof(long));
    long* il = (long*)malloc((size_t)(nl + 1) * sizeof(long));
    long* ir = (long*)malloc((size_t)(nr + 1) * sizeof(long));
    if (!ib || !il || !ir) {
        free(ib);
        free(il);
        free(ir);
        return false;
    }
    for (long k = 0; k < nb; k++)
        ib[k] = in.id(base[k].s, base[k].n);
    for (long k = 0; k < nl; k++)
        il[k] = in.id(left[k].s, left[k].n);
    for (long k = 0; k < nr; k++)
        ir[k] = in.id(right[k].s, right[k].n);
    Diff dl, dr;
    dl.set_algorithm(algorithm_);
    dr.set_algorithm(algorithm_);
    dl.set_max_cost(max_cost_);
    dr.set_max_cost(max_cost_);
    dl.compare(ib, nb, il, nl);
    dr.compare(ib, nb, ir, nr);
    Ids ids;
    ids.l = il;
    ids.r = ir;
    chunks_ = merge_chunks(dl.hunks(), dl.count(), dr.hunks(), dr.count(), same_ids, &ids,
                           &count_);
    bool ok = chunks_ || (dl.count() == 0 && dr.count() == 0);
    free(ib);
    free(il);
    free(ir);
    return ok;
}

char* merge_text(const Chunk* c, long n, const Line* base, long nb, const Line* left,
                 const Line* right, int style, const char* const* labels, size_t* len)
{
    Out o;
    o.add("", 0);
    long at = 0;    /* base lines written up to here */
    for (long i = 0; i < n; i++) {
        o.lines(base, at, c[i].base - at);
        at = c[i].base + c[i].bn;
        switch (c[i].kind) {
        case CHUNK_LEFT:
        case CHUNK_BOTH:
            o.lines(left, c[i].left, c[i].ln);
            break;
        case CHUNK_RIGHT:
            o.lines(right, c[i].right, c[i].rn);
            break;
        default:
            if (style == MARK_BASE) {
                o.lines(base, c[i].base, c[i].bn);
                break;
            }
            o.marker("<<<<<<<", labels ? labels[0] : 0);
            o.lines(left, c[i].left, c[i].ln);
            if (style == MARK_GIT) {
                o.marker("|||||||", labels ? labels[1] : 0);
                o.lines(base, c[i].base, c[i].bn);
            }
            o.marker("=======", 0);
            o.lines(right, c[i].right, c[i].rn);
            o.marker(">>>>>>>", labels ? labels[2] : 0);
            break;
        }
    }
    o.lines(base, at, nb - at);
    if (o.bad) {
        free(o.s);
        return 0;
    }
    if (len)
        *len = o.n;
    return o.s;
}

} /* namespace tv */
