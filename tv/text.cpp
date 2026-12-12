/*
 * tv/text.cpp - diffs of texts (tv/diff.h): lines and their ids, and the
 * unified format.
 */
#include "diff.h"

#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

namespace tv {

namespace {

const unsigned k_space = IGNORE_TRAILING_SPACE | IGNORE_SPACE_CHANGE | IGNORE_ALL_SPACE;
/* The flags that change what is the same text. */
const unsigned k_text = k_space | IGNORE_CASE;

bool is_blank(unsigned char c)
{
    return c == ' ' || c == '\t' || c == '\r' || c == '\v' || c == '\f';
}

/* The next character of s as the flags see it, or -1 at the end. */
int next_char(const char* s, size_t n, size_t* i, unsigned flags)
{
    while (*i < n) {
        unsigned char c = (unsigned char)s[*i];
        if ((flags & k_space) && is_blank(c)) {
            size_t j = *i;
            while (j < n && is_blank((unsigned char)s[j]))
                j++;
            if (flags & IGNORE_ALL_SPACE) {
                *i = j;
                continue;
            }
            if (j == n) {               /* blanks at the end */
                *i = n;
                return -1;
            }
            if (flags & IGNORE_SPACE_CHANGE) {
                *i = j;
                return ' ';
            }
        }
        (*i)++;
        if ((flags & IGNORE_CASE) && c >= 'A' && c <= 'Z')
            c = (unsigned char)(c - 'A' + 'a');
        return c;
    }
    return -1;
}

unsigned long hash_text(const char* s, size_t n, unsigned flags)
{
    unsigned long h = 5381;
    size_t i = 0;
    int c;
    flags &= k_text;
    /* Trailing blanks only (ttrm's default): the bytes before them. */
    if (flags == IGNORE_TRAILING_SPACE) {
        while (n > 0 && is_blank((unsigned char)s[n - 1]))
            n--;
        flags = 0;
    }
    if (!flags) {
        for (i = 0; i < n; i++)
            h = h * 33 + (unsigned char)s[i];
        return h;
    }
    while ((c = next_char(s, n, &i, flags)) >= 0)
        h = h * 33 + (unsigned long)c;
    return h;
}

bool same_text(const char* a, size_t an, const char* b, size_t bn, unsigned flags)
{
    flags &= k_text;
    if (flags == IGNORE_TRAILING_SPACE) {
        while (an > 0 && is_blank((unsigned char)a[an - 1]))
            an--;
        while (bn > 0 && is_blank((unsigned char)b[bn - 1]))
            bn--;
        flags = 0;
    }
    if (!flags)
        return an == bn && memcmp(a, b, an) == 0;
    size_t i = 0, j = 0;
    for (;;) {
        int x = next_char(a, an, &i, flags), y = next_char(b, bn, &j, flags);
        if (x != y)
            return false;
        if (x < 0)
            return true;
    }
}

/* A growing output. */
struct Out {
    char* p;
    size_t n, cap;

    Out() : p(0), n(0), cap(0) {}
    void reserve(size_t more)
    {
        if (n + more + 1 > cap) {
            cap = (n + more + 1) * 2;
            p = (char*)realloc(p, cap);
        }
    }
    void put(const char* s, size_t len)
    {
        reserve(len);
        memcpy(p + n, s, len);
        n += len;
        p[n] = 0;
    }
    void put(char c) { put(&c, 1); }
    void putf(const char* fmt, ...)
    {
        char b[128];
        va_list ap;
        va_start(ap, fmt);
        int k = vsprintf(b, fmt, ap);
        va_end(ap);
        put(b, (size_t)k);
    }
};

/* The unified header's "start,count": a run that is empty is named by
 * the line before it. */
void range(Out& o, char sign, long start, long count)
{
    if (count == 1)
        o.putf(" %c%ld", sign, start + 1);
    else
        o.putf(" %c%ld,%ld", sign, count ? start + 1 : start, count);
}

} /* namespace */

/* ---- Interner ---- */

Interner::Interner(unsigned flags) : flags_(flags), slots_(0), cap_(0), used_(0), next_(0) {}

Interner::~Interner()
{
    free(slots_);
}

bool Interner::blank(const char* s, size_t n)
{
    for (size_t i = 0; i < n; i++)
        if (!is_blank((unsigned char)s[i]))
            return false;
    return true;
}

void Interner::grow()
{
    long old = cap_, i;
    Slot* o = slots_;
    cap_ = cap_ ? cap_ * 2 : 256;
    slots_ = (Slot*)calloc((size_t)cap_, sizeof(Slot));
    for (i = 0; i < cap_; i++)
        slots_[i].id = -1;
    for (i = 0; i < old; i++)
        if (o[i].id >= 0) {
            long k = (long)(o[i].hash & (unsigned long)(cap_ - 1));
            while (slots_[k].id >= 0)
                k = (k + 1) & (cap_ - 1);
            slots_[k] = o[i];
        }
    free(o);
}

long Interner::id(const char* s, size_t n)
{
    if ((used_ + 1) * 2 > cap_)
        grow();
    unsigned long h = hash_text(s, n, flags_);
    long k = (long)(h & (unsigned long)(cap_ - 1));
    while (slots_[k].id >= 0) {
        if (slots_[k].hash == h && same_text(slots_[k].s, slots_[k].n, s, n, flags_))
            return slots_[k].id;
        k = (k + 1) & (cap_ - 1);
    }
    slots_[k].s = s;
    slots_[k].n = n;
    slots_[k].hash = h;
    slots_[k].id = next_++;
    used_++;
    return slots_[k].id;
}

/* ---- lines ---- */

Line* split_lines(const char* text, size_t n, long* count, bool* final_eol)
{
    long lines = 0, k = 0;
    size_t i, start = 0;
    for (i = 0; i < n; i++)
        if (text[i] == '\n')
            lines++;
    if (n > 0 && text[n - 1] != '\n')
        lines++;
    Line* l = (Line*)malloc(sizeof(Line) * (size_t)(lines + 1));
    for (i = 0; i <= n; i++)
        if (i == n ? start < n : text[i] == '\n') {
            l[k].s = text + start;
            l[k].n = i - start;
            k++;
            start = i + 1;
        }
    *count = lines;
    *final_eol = n == 0 || text[n - 1] == '\n';
    return l;
}

/* ---- the unified format ---- */

char* unified(const char* a, size_t an, const char* b, size_t bn, const UnifiedOptions& o,
              size_t* len)
{
    long na, nb, i;
    bool ea, eb;
    Line* la = split_lines(a, an, &na, &ea);
    Line* lb = split_lines(b, bn, &nb, &eb);
    Interner in(o.flags);
    long* ia = (long*)malloc(sizeof(long) * (size_t)(na + 1));
    long* ib = (long*)malloc(sizeof(long) * (size_t)(nb + 1));
    bool* ba = (bool*)malloc(sizeof(bool) * (size_t)(na + 1));
    bool* bb = (bool*)malloc(sizeof(bool) * (size_t)(nb + 1));
    for (i = 0; i < na; i++) {
        ia[i] = in.id(la[i].s, la[i].n);
        ba[i] = Interner::blank(la[i].s, la[i].n);
    }
    for (i = 0; i < nb; i++) {
        ib[i] = in.id(lb[i].s, lb[i].n);
        bb[i] = Interner::blank(lb[i].s, lb[i].n);
    }
    /* A last line without its line end is not the same as any line
     * with one: such lines get ids of their own (negative). */
    Interner bare(o.flags);
    if (!ea && na > 0)
        ia[na - 1] = -1 - bare.id(la[na - 1].s, la[na - 1].n);
    if (!eb && nb > 0)
        ib[nb - 1] = -1 - bare.id(lb[nb - 1].s, lb[nb - 1].n);
    Diff d;
    d.compare(ia, na, ib, nb, ba, bb);

    Out out;
    out.put("", 0);
    int ctx = o.context < 0 ? 0 : o.context;
    long shown = 0, total = d.deleted() + d.inserted();
    if (d.count() > 0 && o.old_name && o.new_name) {
        out.putf("--- ");
        out.put(o.old_name, strlen(o.old_name));
        out.putf("\n+++ ");
        out.put(o.new_name, strlen(o.new_name));
        out.put('\n');
    }
    for (long g = 0; g < d.count();) {
        /* A group: hunks less than two contexts apart. */
        long e = g;
        while (e + 1 < d.count() && d[e + 1].a - (d[e].a + d[e].an) <= 2 * ctx)
            e++;
        long a0 = d[g].a - ctx, a1 = d[e].a + d[e].an + ctx;
        if (a0 < 0)
            a0 = 0;
        if (a1 > na)
            a1 = na;
        long b0 = d[g].b - (d[g].a - a0);
        long b1 = d[e].b + d[e].bn + (a1 - (d[e].a + d[e].an));
        out.put("@@", 2);
        range(out, '-', a0, a1 - a0);
        range(out, '+', b0, b1 - b0);
        out.put(" @@\n", 4);
        long x = a0;
        for (long k = g; k <= e; k++) {
            const Hunk& h = d[k];
            for (; x < h.a; x++) {
                out.put(' ');
                out.put(la[x].s, la[x].n);
                out.put('\n');
                if (x == na - 1 && !ea)
                    out.put("\\ No newline at end of file\n", 28);
            }
            for (i = 0; i < h.an; i++) {
                if (o.max_lines > 0 && shown >= o.max_lines)
                    break;
                out.put('-');
                out.put(la[h.a + i].s, la[h.a + i].n);
                out.put('\n');
                shown++;
                if (h.a + i == na - 1 && !ea)
                    out.put("\\ No newline at end of file\n", 28);
            }
            for (i = 0; i < h.bn; i++) {
                if (o.max_lines > 0 && shown >= o.max_lines)
                    break;
                out.put('+');
                out.put(lb[h.b + i].s, lb[h.b + i].n);
                out.put('\n');
                shown++;
                if (h.b + i == nb - 1 && !eb)
                    out.put("\\ No newline at end of file\n", 28);
            }
            if (o.max_lines > 0 && shown >= o.max_lines)
                break;
            x = h.a + h.an;
        }
        if (o.max_lines > 0 && shown >= o.max_lines) {
            if (total > shown)
                out.putf("... %ld more changed line%s\n", total - shown,
                           total - shown == 1 ? "" : "s");
            break;
        }
        for (; x < a1; x++) {
            out.put(' ');
            out.put(la[x].s, la[x].n);
            out.put('\n');
            if (x == na - 1 && !ea)
                out.put("\\ No newline at end of file\n", 28);
        }
        g = e + 1;
    }
    free(ia);
    free(ib);
    free(ba);
    free(bb);
    free(la);
    free(lb);
    *len = out.n;
    return out.p;
}

} /* namespace tv */
