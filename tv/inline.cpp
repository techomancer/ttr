/*
 * tv/inline.cpp - inside a block of changed lines (tv/diff.h): which old
 * line became which new one, and which bytes of a pair changed.
 *
 * Pairing: each line's character pairs (bigrams, blanks at the ends left
 * out) as a sorted list; two lines are alike by the Dice coefficient of
 * their lists (twice the pairs they share over the pairs they have). The
 * pairs are then chosen in order, as a longest common subsequence
 * weighted by likeness, over lines at least 40% alike.
 *
 * Changes in a pair: the lines cut into tokens (words, runs of blanks,
 * single other characters) compared with Diff; each changed run of
 * tokens narrowed to the bytes that differ (a common start and end taken
 * off, at character boundaries), and changes a byte or two apart joined.
 */
#include "diff.h"

#include <stdlib.h>
#include <string.h>

namespace tv {

namespace {

const long k_pair_limit = 300 * 300;  /* bigger blocks pair by position */
const long k_alike = 400;             /* per mille, the least to pair */

bool blank(unsigned char c)
{
    return c == ' ' || c == '\t' || c == '\r' || c == '\f' || c == '\v';
}

bool word(unsigned char c)
{
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') ||
           c == '_' || c >= 0x80;
}

/* The same byte, as the flags see it. */
bool same(char x, char y, bool fold)
{
    if (x == y)
        return true;
    if (!fold)
        return false;
    if (x >= 'A' && x <= 'Z')
        x = (char)(x - 'A' + 'a');
    if (y >= 'A' && y <= 'Z')
        y = (char)(y - 'A' + 'a');
    return x == y;
}

/* Inside a multibyte character, not at its start. */
bool cont(unsigned char c)
{
    return (c & 0xc0) == 0x80;
}

void trim(const char* s, size_t n, size_t* b, size_t* e)
{
    *b = 0;
    *e = n;
    while (*b < *e && blank((unsigned char)s[*b]))
        (*b)++;
    while (*e > *b && blank((unsigned char)s[*e - 1]))
        (*e)--;
}

int cmp_unsigned(const void* x, const void* y)
{
    unsigned a = *(const unsigned*)x, b = *(const unsigned*)y;
    return a < b ? -1 : a > b ? 1 : 0;
}

struct Grams {
    unsigned* h;
    long n;
};

void make_grams(const Line& l, Grams* g)
{
    size_t b, e, i;
    trim(l.s, l.n, &b, &e);
    long k = e - b >= 2 ? (long)(e - b - 1) : (long)(e - b);
    g->h = (unsigned*)malloc(sizeof(unsigned) * (size_t)(k + 1));
    g->n = k;
    if (e - b == 1)
        g->h[0] = (unsigned char)l.s[b];
    else
        for (i = b; i + 1 < e; i++)
            g->h[i - b] = 0x10000u | ((unsigned)(unsigned char)l.s[i] << 8) |
                          (unsigned char)l.s[i + 1];
    qsort(g->h, (size_t)k, sizeof(unsigned), cmp_unsigned);
}

/* Per mille. Two blank lines are alike. */
long alike(const Grams& x, const Grams& y)
{
    if (!x.n && !y.n)
        return 1000;
    long i = 0, j = 0, common = 0;
    while (i < x.n && j < y.n) {
        if (x.h[i] < y.h[j]) {
            i++;
        } else if (x.h[i] > y.h[j]) {
            j++;
        } else {
            common++;
            i++;
            j++;
        }
    }
    return 2000 * common / (x.n + y.n);
}

struct Tok {
    size_t at, n;
    bool blank;
};

/* The tokens of a line; malloc'd. */
Tok* tokens(const char* s, size_t n, long* count)
{
    Tok* t = (Tok*)malloc(sizeof(Tok) * (n + 1));
    long k = 0;
    size_t i = 0;
    while (i < n) {
        unsigned char c = (unsigned char)s[i];
        size_t j = i + 1;
        if (blank(c)) {
            while (j < n && blank((unsigned char)s[j]))
                j++;
        } else if (word(c)) {
            while (j < n && word((unsigned char)s[j]))
                j++;
        }
        t[k].at = i;
        t[k].n = j - i;
        t[k].blank = blank(c);
        k++;
        i = j;
    }
    *count = k;
    return t;
}

/* A changed run, before narrowing and joining. */
struct Change {
    size_t a0, a1, b0, b1;
};

} /* namespace */

long* pair_lines(const Line* a, long an, const Line* b, long bn)
{
    long i, j;
    if (bn <= 0)
        return 0;
    long* pb = (long*)malloc(sizeof(long) * (size_t)bn);
    if (an <= 0 || an * bn > k_pair_limit) {
        for (j = 0; j < bn; j++)
            pb[j] = j < an ? j : -1;
        return pb;
    }
    Grams* ga = (Grams*)malloc(sizeof(Grams) * (size_t)an);
    Grams* gb = (Grams*)malloc(sizeof(Grams) * (size_t)bn);
    for (i = 0; i < an; i++)
        make_grams(a[i], &ga[i]);
    for (j = 0; j < bn; j++)
        make_grams(b[j], &gb[j]);
    /* best[i][j]: the most likeness pairing a[0..i) with b[0..j) gets;
     * w[i][j]: a[i] and b[j] alike enough (or 0). */
    long w1 = bn + 1;
    long* best = (long*)calloc((size_t)((an + 1) * w1), sizeof(long));
    long* w = (long*)malloc(sizeof(long) * (size_t)(an * bn));
    for (i = 0; i < an; i++)
        for (j = 0; j < bn; j++) {
            long l = alike(ga[i], gb[j]);
            w[i * bn + j] = l >= k_alike ? l : 0;
        }
    for (i = 1; i <= an; i++)
        for (j = 1; j <= bn; j++) {
            long v = best[(i - 1) * w1 + j];
            if (best[i * w1 + j - 1] > v)
                v = best[i * w1 + j - 1];
            long d = w[(i - 1) * bn + j - 1];
            if (d && best[(i - 1) * w1 + j - 1] + d > v)
                v = best[(i - 1) * w1 + j - 1] + d;
            best[i * w1 + j] = v;
        }
    for (j = 0; j < bn; j++)
        pb[j] = -1;
    i = an;
    j = bn;
    while (i > 0 && j > 0) {
        long d = w[(i - 1) * bn + j - 1];
        if (d && best[i * w1 + j] == best[(i - 1) * w1 + j - 1] + d) {
            pb[j - 1] = i - 1;
            i--;
            j--;
        } else if (best[i * w1 + j] == best[(i - 1) * w1 + j]) {
            i--;
        } else {
            j--;
        }
    }
    for (i = 0; i < an; i++)
        free(ga[i].h);
    for (j = 0; j < bn; j++)
        free(gb[j].h);
    free(ga);
    free(gb);
    free(best);
    free(w);
    return pb;
}

LineDiff::LineDiff() : sa_(0), sb_(0), na_(0), nb_(0), cap_a_(0), cap_b_(0), whole_(false) {}

LineDiff::~LineDiff()
{
    free(sa_);
    free(sb_);
}

void LineDiff::add(bool side_b, size_t at, size_t n)
{
    Span** s = side_b ? &sb_ : &sa_;
    long* count = side_b ? &nb_ : &na_;
    long* cap = side_b ? &cap_b_ : &cap_a_;
    if (!n)
        return;
    if (*count == *cap) {
        *cap = *cap ? *cap * 2 : 8;
        *s = (Span*)realloc(*s, sizeof(Span) * (size_t)*cap);
    }
    (*s)[*count].at = at;
    (*s)[*count].n = n;
    (*count)++;
}

void LineDiff::compare(const char* a, size_t an, const char* b, size_t bn, unsigned flags)
{
    na_ = nb_ = 0;
    whole_ = false;
    long nta, ntb, i, k;
    Tok* ta = tokens(a, an, &nta);
    Tok* tb = tokens(b, bn, &ntb);
    bool fold = (flags & IGNORE_CASE) != 0;
    bool drop_all = (flags & IGNORE_ALL_SPACE) != 0;
    bool one_blank = (flags & IGNORE_SPACE_CHANGE) != 0;
    bool drop_end = (flags & (IGNORE_TRAILING_SPACE | IGNORE_SPACE_CHANGE)) != 0;
    /* The tokens compared (ids), and which token each is. */
    Interner in(flags & IGNORE_CASE);
    long blank_id = in.fresh();
    long* ia = (long*)malloc(sizeof(long) * (size_t)(nta + 1));
    long* ib = (long*)malloc(sizeof(long) * (size_t)(ntb + 1));
    long* xa = (long*)malloc(sizeof(long) * (size_t)(nta + 1));
    long* xb = (long*)malloc(sizeof(long) * (size_t)(ntb + 1));
    long ma = 0, mb = 0;
    for (k = 0; k < 2; k++) {
        const char* s = k ? b : a;
        Tok* t = k ? tb : ta;
        long nt = k ? ntb : nta;
        long* ids = k ? ib : ia;
        long* xs = k ? xb : xa;
        long* m = k ? &mb : &ma;
        for (i = 0; i < nt; i++) {
            if (t[i].blank && (drop_all || (drop_end && i == nt - 1)))
                continue;
            ids[*m] = t[i].blank && one_blank ? blank_id : in.id(s + t[i].at, t[i].n);
            xs[(*m)++] = i;
        }
    }
    Diff d;
    d.compare(ia, ma, ib, mb);

    /* Changed runs in bytes, narrowed. */
    Change* ch = (Change*)malloc(sizeof(Change) * (size_t)(d.count() + 1));
    long nch = 0;
    for (k = 0; k < d.count(); k++) {
        const Hunk& h = d[k];
        Change c;
        /* An empty side sits where the next compared token starts (or
         * where the last ends). */
        if (h.an) {
            c.a0 = ta[xa[h.a]].at;
            c.a1 = ta[xa[h.a + h.an - 1]].at + ta[xa[h.a + h.an - 1]].n;
        } else {
            c.a0 = c.a1 = h.a < ma ? ta[xa[h.a]].at
                                   : (ma ? ta[xa[ma - 1]].at + ta[xa[ma - 1]].n : 0);
        }
        if (h.bn) {
            c.b0 = tb[xb[h.b]].at;
            c.b1 = tb[xb[h.b + h.bn - 1]].at + tb[xb[h.b + h.bn - 1]].n;
        } else {
            c.b0 = c.b1 = h.b < mb ? tb[xb[h.b]].at
                                   : (mb ? tb[xb[mb - 1]].at + tb[xb[mb - 1]].n : 0);
        }
        while (c.a0 < c.a1 && c.b0 < c.b1 && same(a[c.a0], b[c.b0], fold))
            c.a0++, c.b0++;
        while (c.a0 > 0 && c.a0 < an && cont((unsigned char)a[c.a0]))
            c.a0--, c.b0--;
        while (c.a1 > c.a0 && c.b1 > c.b0 && same(a[c.a1 - 1], b[c.b1 - 1], fold))
            c.a1--, c.b1--;
        while (c.a1 < an && c.a1 > c.a0 && cont((unsigned char)a[c.a1]))
            c.a1++, c.b1++;
        /* Join it to the last when only a byte or two lie between. */
        if (nch && c.a0 - ch[nch - 1].a1 <= 2 && c.b0 - ch[nch - 1].b1 <= 2) {
            ch[nch - 1].a1 = c.a1;
            ch[nch - 1].b1 = c.b1;
        } else {
            ch[nch++] = c;
        }
    }

    size_t sum_a = 0, sum_b = 0, a0, a1, b0, b1;
    for (k = 0; k < nch; k++) {
        sum_a += ch[k].a1 - ch[k].a0;
        sum_b += ch[k].b1 - ch[k].b0;
    }
    trim(a, an, &a0, &a1);
    trim(b, bn, &b0, &b1);
    if (nch && (sum_a + sum_b) * 2 > (a1 - a0) + (b1 - b0)) {
        whole_ = true;
        add(false, a0, a1 - a0);
        add(true, b0, b1 - b0);
    } else {
        for (k = 0; k < nch; k++) {
            add(false, ch[k].a0, ch[k].a1 - ch[k].a0);
            add(true, ch[k].b0, ch[k].b1 - ch[k].b0);
        }
    }
    free(ch);
    free(ta);
    free(tb);
    free(ia);
    free(ib);
    free(xa);
    free(xb);
}

} /* namespace tv */
