/*
 * te/diff.cpp - line diffs (te/diff.h). The equal lines at the start and
 * the end are taken off first; Myers' greedy search runs on what is left,
 * keeping each step's furthest reaching paths to walk back along.
 */
#include "diff.h"

#include <stdlib.h>
#include <string.h>

namespace te {

namespace {

unsigned long hash_line(const char* s, size_t n)
{
    unsigned long h = 5381;
    for (size_t i = 0; i < n; i++)
        h = h * 33 + (unsigned char)s[i];
    return h;
}

struct Lines {
    const Document* d;
    unsigned long* h;
};

bool same(const Lines& a, long i, const Lines& b, long j)
{
    return a.h[i] == b.h[j] && a.d->length(i) == b.d->length(j) &&
           memcmp(a.d->line(i), b.d->line(j), a.d->length(i)) == 0;
}

/* The lines' text joined by line ends. */
char* join(const Document& d, long from, long count, size_t* n)
{
    size_t len = 0;
    long i;
    for (i = 0; i < count; i++)
        len += d.length(from + i) + 1;
    char* s = (char*)malloc(len + 1);
    size_t at = 0;
    for (i = 0; i < count; i++) {
        memcpy(s + at, d.line(from + i), d.length(from + i));
        at += d.length(from + i);
        if (i + 1 < count)
            s[at++] = '\n';
    }
    s[at] = 0;
    *n = at;
    return s;
}

} /* namespace */

Hunk* diff_lines(const Document& from, const Document& to, long* count, long limit)
{
    long n = from.lines(), m = to.lines();
    long i;
    Lines A, B;
    *count = 0;
    A.d = &from;
    B.d = &to;
    A.h = (unsigned long*)malloc(sizeof(unsigned long) * (size_t)(n + 1));
    B.h = (unsigned long*)malloc(sizeof(unsigned long) * (size_t)(m + 1));
    for (i = 0; i < n; i++)
        A.h[i] = hash_line(from.line(i), from.length(i));
    for (i = 0; i < m; i++)
        B.h[i] = hash_line(to.line(i), to.length(i));

    long p = 0, s = 0;
    while (p < n && p < m && same(A, p, B, p))
        p++;
    while (s < n - p && s < m - p && same(A, n - 1 - s, B, m - 1 - s))
        s++;
    long N = n - p - s, M = m - p - s;
    if (N == 0 && M == 0) {
        free(A.h);
        free(B.h);
        return 0;
    }

    /* Which lines of the middle go (del) and which come (ins). */
    bool* del = (bool*)calloc((size_t)N + 1, sizeof(bool));
    bool* ins = (bool*)calloc((size_t)M + 1, sizeof(bool));
    long maxd = N + M;
    if (limit > 0 && maxd > limit)
        maxd = limit;
    bool found = false;
    if (N > 0 && M > 0) {
        long off = maxd + 1;
        long* v = (long*)calloc((size_t)(2 * maxd + 3), sizeof(long));
        long** trace = (long**)malloc(sizeof(long*) * (size_t)(maxd + 1));
        long d, k, D = 0;
        for (d = 0; d <= maxd && !found; d++) {
            /* The paths as they were before this step, k = -d .. d. */
            trace[d] = (long*)malloc(sizeof(long) * (size_t)(2 * d + 1));
            memcpy(trace[d], v + off - d, sizeof(long) * (size_t)(2 * d + 1));
            for (k = -d; k <= d; k += 2) {
                long x;
                if (k == -d || (k != d && v[off + k - 1] < v[off + k + 1]))
                    x = v[off + k + 1];
                else
                    x = v[off + k - 1] + 1;
                long y = x - k;
                while (x < N && y < M && same(A, p + x, B, p + y)) {
                    x++;
                    y++;
                }
                v[off + k] = x;
                if (x >= N && y >= M) {
                    found = true;
                    D = d;
                    break;
                }
            }
        }
        if (found) {
            long x = N, y = M;
            for (d = D; d > 0; d--) {
                const long* t = trace[d] + d;   /* t[k], k = -d .. d */
                k = x - y;
                long pk;
                if (k == -d || (k != d && t[k - 1] < t[k + 1]))
                    pk = k + 1;
                else
                    pk = k - 1;
                long px = t[pk], py = px - pk;
                /* Back along the equal lines, then the one change. */
                while (x > px && y > py && (pk == k + 1 ? y - 1 > py : x - 1 > px)) {
                    x--;
                    y--;
                }
                if (pk == k + 1)
                    ins[py] = true;
                else
                    del[px] = true;
                x = px;
                y = py;
            }
            for (d = 0; d <= D; d++)
                free(trace[d]);
        } else {
            for (d = 0; d <= maxd; d++)
                free(trace[d]);
        }
        free(trace);
        free(v);
    }
    if (!found) {
        for (i = 0; i < N; i++)
            del[i] = true;
        for (i = 0; i < M; i++)
            ins[i] = true;
    }

    /* The kept lines pair up in order; what lies between two pairs is a
     * hunk. */
    long cap = 8;
    Hunk* h = (Hunk*)malloc(sizeof(Hunk) * (size_t)cap);
    long x = 0, y = 0;
    while (x < N || y < M) {
        if (x < N && y < M && !del[x] && !ins[y]) {
            x++;
            y++;
            continue;
        }
        Hunk k;
        k.a = p + x;
        k.b = p + y;
        while (x < N && del[x])
            x++;
        while (y < M && ins[y])
            y++;
        k.an = p + x - k.a;
        k.bn = p + y - k.b;
        if (*count == cap) {
            cap *= 2;
            h = (Hunk*)realloc(h, sizeof(Hunk) * (size_t)cap);
        }
        h[(*count)++] = k;
    }
    free(del);
    free(ins);
    free(A.h);
    free(B.h);
    if (*count == 0) {
        free(h);
        return 0;
    }
    return h;
}

void replace_lines(Document& d, long at, long n, const Document& src, long from, long count)
{
    size_t len = 0;
    char* t = count > 0 ? join(src, from, count, &len) : 0;
    if (n > 0 && count > 0) {
        Pos a(at, 0), b(at + n - 1, d.length(at + n - 1));
        d.erase(a, b);
        d.insert(a, t, len);
    } else if (count > 0) {
        if (at < d.lines()) {
            d.insert(Pos(at, 0), "\n", 1);
            d.insert(Pos(at, 0), t, len);
        } else {
            Pos e = d.insert(d.end(), "\n", 1);
            d.insert(e, t, len);
        }
    } else if (n > 0) {
        if (at + n < d.lines())
            d.erase(Pos(at, 0), Pos(at + n, 0));
        else if (at > 0)
            d.erase(Pos(at - 1, d.length(at - 1)), d.end());
        else
            d.erase(Pos(0, 0), d.end());
    }
    free(t);
}

} /* namespace te */
