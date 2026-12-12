/*
 * tv-bench: how long tv takes on big texts (ttrm/DESIGN.md section 4.4).
 * It makes its texts itself, so it runs the same everywhere:
 *
 *   build/tv_bench [LINES]      (default 2,000,000; use fewer on an Indy)
 *
 * For each case: the time to cut both texts into lines, then to compare
 * them with Myers and with histogram, the hunks, and whether the diff is
 * the shortest.
 */
#include "../diff.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/time.h>

static double now()
{
    struct timeval t;
    gettimeofday(&t, 0);
    return t.tv_sec + t.tv_usec * 1e-6;
}

static unsigned long g_seed = 1;
static long rnd(long n)
{
    g_seed = g_seed * 1103515245UL + 12345UL;
    return (long)((g_seed >> 8) % (unsigned long)n);
}

/* A growing text. */
struct Text {
    char* p;
    size_t n, cap;
    Text() : p(0), n(0), cap(0) {}
    ~Text() { free(p); }
    void line(const char* fmt, long x, long y)
    {
        if (n + 64 > cap) {
            cap = cap ? cap * 2 : 1 << 20;
            p = (char*)realloc(p, cap);
        }
        n += (size_t)sprintf(p + n, fmt, x, y);
    }
};

static void run(const char* name, const Text& a, const Text& b)
{
    long n, m, i;
    bool ea, eb;
    double t0 = now();
    tv::Line* la = tv::split_lines(a.p, a.n, &n, &ea);
    tv::Line* lb = tv::split_lines(b.p, b.n, &m, &eb);
    double t1 = now();
    printf("%-34s %8ld lines, split %6.3f s\n", name, n, t1 - t0);
    for (i = 0; i < 2; i++) {
        tv::Diff d;
        d.set_algorithm(i ? tv::HISTOGRAM : tv::MYERS);
        t0 = now();
        d.compare_lines(la, n, lb, m);
        t1 = now();
        printf("    %-9s %7.3f s  %7ld hunks  -%ld +%ld%s\n", i ? "histogram" : "myers", t1 - t0,
               d.count(), d.deleted(), d.inserted(), d.exact() ? "" : "  (not the shortest)");
    }
    free(la);
    free(lb);
}

int main(int argc, char** argv)
{
    long lines = argc > 1 ? atol(argv[1]) : 2000000;
    long small = lines / 10, i;
    if (lines < 100) {
        fprintf(stderr, "usage: tv_bench [LINES]\n");
        return 2;
    }
    {
        Text a, b, c;
        for (i = 0; i < lines; i++) {
            long r = rnd(1000000000L);
            a.line("line %ld some text payload %ld\n", i, r);
            /* b: 1,000 scattered changes, removals and additions */
            long e = rnd(lines);
            if (e < 400)
                b.line("changed %ld %ld\n", i, 0);
            else if (e < 700)
                ;
            else if (e < 1000) {
                b.line("added %ld %ld\n", i, 0);
                b.line("line %ld some text payload %ld\n", i, r);
            } else
                b.line("line %ld some text payload %ld\n", i, r);
            /* c: every fifth line changed */
            if (i % 5 == 0)
                c.line("x%ld%.0ld\n", i, 0);
            else
                c.line("line %ld some text payload %ld\n", i, r);
        }
        run("1,000 scattered changes", a, b);
        run("every fifth line changed", a, c);
    }
    {
        Text a, b;
        for (i = 0; i < small; i++) {
            a.line("%ld%.0ld\n", rnd(30), 0);
            b.line("%ld%.0ld\n", rnd(30), 0);
        }
        run("30 distinct lines, unrelated", a, b);
    }
    {
        Text a, b;
        long* order = (long*)malloc(sizeof(long) * (size_t)small);
        for (i = 0; i < small; i++)
            order[i] = i;
        for (i = small - 1; i > 0; i--) {
            long j = rnd(i + 1), t = order[i];
            order[i] = order[j];
            order[j] = t;
        }
        for (i = 0; i < small; i++) {
            a.line("%ld%.0ld\n", i, 0);
            b.line("%ld%.0ld\n", order[i], 0);
        }
        free(order);
        run("distinct lines, shuffled", a, b);
    }
    return 0;
}
