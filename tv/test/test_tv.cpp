/* Tests for tv: hunks, shortest diffs, the cost limit, white space,
 * where runs are placed, and the unified format. */
#include "../diff.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

static int g_checks, g_failures;

#define CHECK(c) check((c), __FILE__, __LINE__, #c)
#define CHECK_STR(got, want) check_str((got), (want), __FILE__, __LINE__)

static void check(bool ok, const char* file, int line, const char* what)
{
    g_checks++;
    if (!ok) {
        g_failures++;
        printf("%s:%d: failed: %s\n", file, line, what);
    }
}

static void check_str(const char* got, const char* want, const char* file, int line)
{
    g_checks++;
    if (strcmp(got, want) != 0) {
        g_failures++;
        printf("%s:%d: got:\n%s\nwant:\n%s\n", file, line, got, want);
    }
}

/* Lines of a text, compared. */
static void diff_text(tv::Diff& d, const char* a, const char* b, unsigned flags = 0)
{
    long na, nb;
    bool ea, eb;
    tv::Line* la = tv::split_lines(a, strlen(a), &na, &ea);
    tv::Line* lb = tv::split_lines(b, strlen(b), &nb, &eb);
    d.compare_lines(la, na, lb, nb, flags);
    free(la);
    free(lb);
}

/* Applying the hunks to a gives b; they are in order and apart. */
static bool hunks_work(const tv::Diff& d, const long* a, long n, const long* b, long m)
{
    long x = 0, y = 0, k, i;
    for (k = 0; k < d.count(); k++) {
        const tv::Hunk& h = d[k];
        if (h.a < x || h.b < y || h.a - x != h.b - y)
            return false;
        if (k > 0 && h.a == x)          /* no equal element between */
            return false;
        for (; x < h.a; x++, y++)
            if (a[x] != b[y])
                return false;
        x += h.an;
        y += h.bn;
    }
    if (x > n || y > m || n - x != m - y)
        return false;
    for (i = 0; x + i < n; i++)
        if (a[x + i] != b[y + i])
            return false;
    return true;
}

/* The longest common subsequence, the slow way. */
static long lcs(const long* a, long n, const long* b, long m)
{
    long* row = (long*)calloc((size_t)(m + 1) * 2, sizeof(long));
    long* prev = row;
    long* cur = row + m + 1;
    for (long i = 1; i <= n; i++) {
        for (long j = 1; j <= m; j++)
            cur[j] = a[i - 1] == b[j - 1]               ? prev[j - 1] + 1
                     : prev[j] > cur[j - 1] ? prev[j] : cur[j - 1];
        long* t = prev;
        prev = cur;
        cur = t;
    }
    long r = prev[m];
    free(row);
    return r;
}

static unsigned long g_seed = 12345;
static long rnd(long n)
{
    g_seed = g_seed * 1103515245UL + 12345UL;
    return (long)((g_seed >> 16) % (unsigned long)n);
}

static void test_basic()
{
    tv::Diff d;
    diff_text(d, "one\ntwo\nthree\n", "one\ntwo\nthree\n");
    CHECK(d.count() == 0 && d.exact());
    diff_text(d, "one\ntwo\nthree\n", "one\nTWO\nthree\n");
    CHECK(d.count() == 1 && d[0].a == 1 && d[0].an == 1 && d[0].b == 1 && d[0].bn == 1);
    diff_text(d, "", "a\nb\n");
    CHECK(d.count() == 1 && d[0].a == 0 && d[0].an == 0 && d[0].b == 0 && d[0].bn == 2);
    diff_text(d, "1\n2\n3\n4\n5\n6\n7\n", "1\nnew\n2\n3\n4\n6\n7\n");
    CHECK(d.count() == 2);
    if (d.count() == 2) {
        CHECK(d[0].a == 1 && d[0].an == 0 && d[0].b == 1 && d[0].bn == 1);
        CHECK(d[1].a == 4 && d[1].an == 1 && d[1].b == 5 && d[1].bn == 0);
    }
    CHECK(d.deleted() == 1 && d.inserted() == 1);
    long n;
    tv::Hunk* h = d.take(&n);
    CHECK(n == 2 && h && d.count() == 0);
    free(h);

    /* Any sequence: letters. */
    const char* s1 = "kitten";
    const char* s2 = "sitting";
    long a[6], b[7], i;
    for (i = 0; i < 6; i++)
        a[i] = s1[i];
    for (i = 0; i < 7; i++)
        b[i] = s2[i];
    d.compare(a, 6, b, 7);
    CHECK(d.deleted() + d.inserted() == 6 + 7 - 2 * lcs(a, 6, b, 7));
    CHECK(hunks_work(d, a, 6, b, 7));
}

/* Random sequences: the hunks are right, and as short as can be. */
static void test_random()
{
    int bad = 0, longer = 0, inexact = 0;
    tv::Diff d;
    for (int round = 0; round < 3000; round++) {
        long a[80], b[90], n = rnd(60), m = 0, i;
        long alphabet = 2 + rnd(6);
        for (i = 0; i < n; i++)
            a[i] = rnd(alphabet);
        /* b: a with some taken out, changed and added, or unrelated. */
        if (round % 10 == 0) {
            m = rnd(60);
            for (i = 0; i < m; i++)
                b[i] = rnd(alphabet);
        } else {
            for (i = 0; i < n && m < 88; i++) {
                long r = rnd(8);
                if (r == 0)
                    continue;
                if (r == 1)
                    b[m++] = rnd(alphabet);
                b[m++] = r == 2 ? rnd(alphabet) : a[i];
            }
        }
        d.set_max_cost(round % 7 == 0 ? 2 : 0);
        d.compare(a, n, b, m);
        if (!hunks_work(d, a, n, b, m))
            bad++;
        if (d.exact() && d.deleted() + d.inserted() != n + m - 2 * lcs(a, n, b, m))
            longer++;
        if (round % 7 != 0 && !d.exact())
            inexact++;
    }
    CHECK(bad == 0);
    CHECK(longer == 0);
    CHECK(inexact == 0);
}

/* Big inputs in linear memory, and the cost limit on unrelated ones. */
static void test_big()
{
    const long n = 200000;
    long* a = (long*)malloc(sizeof(long) * n);
    long* b = (long*)malloc(sizeof(long) * (n + 100));
    long i, m = 0;
    for (i = 0; i < n; i++)
        a[i] = i;
    for (i = 0; i < n; i++) {
        if (i % 2000 == 1000)
            b[m++] = -i;            /* changed */
        else
            b[m++] = a[i];
    }
    tv::Diff d;
    clock_t t = clock();
    d.compare(a, n, b, m);
    CHECK(d.count() == 100 && d.exact());
    CHECK(hunks_work(d, a, n, b, m));
    /* Nothing in common: one hunk, quickly, with the limit. */
    for (i = 0; i < n; i++)
        b[i] = -1 - i;
    d.compare(a, 20000, b, 20000);
    CHECK(d.count() == 1 && d[0].an == 20000 && d[0].bn == 20000);
    CHECK((clock() - t) / CLOCKS_PER_SEC < 20);
    free(a);
    free(b);
}

static void test_space()
{
    tv::Diff d;
    diff_text(d, "a b\nc\n", "a b  \nc\n");
    CHECK(d.count() == 1);
    diff_text(d, "a b\nc\n", "a b  \nc\n", tv::IGNORE_TRAILING_SPACE);
    CHECK(d.count() == 0);
    diff_text(d, "a b\r\nc\r\n", "a b\nc\n", tv::IGNORE_TRAILING_SPACE);
    CHECK(d.count() == 0);
    diff_text(d, "a b\n", "a   b\n", tv::IGNORE_TRAILING_SPACE);
    CHECK(d.count() == 1);
    diff_text(d, "a b\n", "a \t b\n", tv::IGNORE_SPACE_CHANGE);
    CHECK(d.count() == 0);
    diff_text(d, "a b\n", "ab\n", tv::IGNORE_SPACE_CHANGE);
    CHECK(d.count() == 1);
    diff_text(d, "a b\n", "ab \n", tv::IGNORE_ALL_SPACE);
    CHECK(d.count() == 0);
}

/* A new function after another: the hunk is the function and the
 * blank line after it, wherever the search put it. */
static void test_slide()
{
    tv::Diff d;
    diff_text(d, "int f()\n{\n}\n\nint main()\n{\n}\n",
              "int f()\n{\n}\n\nint g()\n{\n}\n\nint main()\n{\n}\n");
    CHECK(d.count() == 1);
    if (d.count() == 1)
        CHECK(d[0].a == 4 && d[0].an == 0 && d[0].b == 4 && d[0].bn == 4);
    /* Taking out a repeated line: the last of the run, as diff does. */
    diff_text(d, "x\na\na\na\ny\n", "x\na\na\ny\n");
    CHECK(d.count() == 1 && d[0].a == 3 && d[0].an == 1);
}

static void test_unified()
{
    tv::UnifiedOptions o;
    size_t n;
    char* u = tv::unified("same\n", 5, "same\n", 5, o, &n);
    CHECK(n == 0 && u && !*u);
    free(u);

    const char* a = "1\n2\n3\n4\n5\n6\n7\n8\n9\n10\n11\n12\n";
    const char* b = "1\n2\n3\nfour\n5\n6\n7\n8\n9\n10\n11\n12\n13\n";
    o.old_name = "a/x";
    o.new_name = "b/x";
    u = tv::unified(a, strlen(a), b, strlen(b), o, &n);
    CHECK_STR(u, "--- a/x\n+++ b/x\n"
                 "@@ -1,7 +1,7 @@\n 1\n 2\n 3\n-4\n+four\n 5\n 6\n 7\n"
                 "@@ -10,3 +10,4 @@\n 10\n 11\n 12\n+13\n");
    free(u);
    o.old_name = o.new_name = 0;
    o.context = 1;
    u = tv::unified(a, strlen(a), b, strlen(b), o, &n);
    CHECK_STR(u, "@@ -3,3 +3,3 @@\n 3\n-4\n+four\n 5\n@@ -12 +12,2 @@\n 12\n+13\n");
    free(u);
    /* Hunks whose contexts meet are one. */
    o.context = 4;
    u = tv::unified(a, strlen(a), b, strlen(b), o, &n);
    CHECK(strncmp(u, "@@ -1,12 +1,13 @@\n", 18) == 0);
    free(u);

    /* Line ends at the end of the file. */
    o.context = 3;
    u = tv::unified("a\nb", 3, "a\nb\n", 4, o, &n);
    CHECK_STR(u, "@@ -1,2 +1,2 @@\n a\n-b\n\\ No newline at end of file\n+b\n");
    free(u);
    /* A last line without its line end is not any line with one. */
    u = tv::unified("x", 1, "x\ny", 3, o, &n);
    CHECK_STR(u, "@@ -1 +1,2 @@\n-x\n\\ No newline at end of file\n+x\n+y\n"
                 "\\ No newline at end of file\n");
    free(u);
    /* A new file, and one emptied. */
    u = tv::unified("", 0, "x\ny\n", 4, o, &n);
    CHECK_STR(u, "@@ -0,0 +1,2 @@\n+x\n+y\n");
    free(u);
    u = tv::unified("x\n", 2, "", 0, o, &n);
    CHECK_STR(u, "@@ -1 +0,0 @@\n-x\n");
    free(u);

    /* At most so many lines of changes. */
    o.max_lines = 2;
    o.context = 0;
    u = tv::unified("a\nb\nc\n", 6, "A\nB\nC\n", 6, o, &n);
    CHECK_STR(u, "@@ -1,3 +1,3 @@\n-a\n-b\n... 4 more changed lines\n");
    free(u);
}

int main()
{
    test_basic();
    test_random();
    test_big();
    test_space();
    test_slide();
    test_unified();
    printf("tv: %d checks, %d failures\n", g_checks, g_failures);
    return g_failures ? 1 : 0;
}
