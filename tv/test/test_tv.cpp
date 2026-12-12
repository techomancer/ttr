/* Tests for tv: hunks, shortest diffs, the cost limit, white space,
 * where runs are placed, and the unified format. */
#include "../diff.h"
#include "../merge.h"

#include <stdio.h>
#include <limits.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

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

/* Many changes: each its own hunk, never one block of everything
 * (lines only one side has are set aside before the search); and where
 * the search goes past its limit, still many small hunks. */
static void test_dense()
{
    const long n = 100000;
    long* a = (long*)malloc(sizeof(long) * n);
    long* b = (long*)malloc(sizeof(long) * n);
    long i;
    for (i = 0; i < n; i++) {
        a[i] = i;
        b[i] = i % 5 == 0 ? -1 - i : i;
    }
    tv::Diff d;
    clock_t t = clock();
    d.compare(a, n, b, n);
    CHECK(d.count() == n / 5 && d.exact());
    CHECK(hunks_work(d, a, n, b, n));
    /* Few distinct elements: nothing to set aside, the search is too
     * costly, and is split. */
    for (i = 0; i < n; i++) {
        a[i] = rnd(30);
        b[i] = rnd(30);
    }
    d.set_max_cost(256);
    d.compare(a, 20000, b, 20000);
    CHECK(hunks_work(d, a, 20000, b, 20000));
    CHECK(!d.exact() && d.count() > 1000);
    CHECK(d.deleted() < 20000);
    /* Ids far apart are not counted, and that still works. */
    for (i = 0; i < 1000; i++) {
        a[i] = i % 3 == 0 ? LONG_MIN + i : LONG_MAX - i;
        b[i] = i % 4 == 0 ? LONG_MIN + i : LONG_MAX - i;
    }
    d.set_max_cost(0);
    d.compare(a, 1000, b, 1000);
    CHECK(hunks_work(d, a, 1000, b, 1000) && d.exact());
    CHECK(d.deleted() + d.inserted() == 2000 - 2 * lcs(a, 1000, b, 1000));
    CHECK((clock() - t) / CLOCKS_PER_SEC < 20);
    free(a);
    free(b);
}

/* Histogram: correct on random sequences, and code lines up by its
 * functions (the example of "How different are different diff
 * algorithms in Git?", Nugroho et al., 2019). */
static void test_histogram()
{
    int bad = 0;
    tv::Diff d;
    d.set_algorithm(tv::HISTOGRAM);
    for (int round = 0; round < 3000; round++) {
        long a[80], b[90], n = rnd(60), m = 0, i;
        long alphabet = 2 + rnd(round % 2 ? 6 : 200);
        for (i = 0; i < n; i++)
            a[i] = rnd(alphabet);
        for (i = 0; i < n && m < 88; i++) {
            long r = rnd(8);
            if (r == 0)
                continue;
            if (r == 1)
                b[m++] = rnd(alphabet);
            b[m++] = r == 2 ? rnd(alphabet) : a[i];
        }
        d.compare(a, n, b, m);
        if (!hunks_work(d, a, n, b, m))
            bad++;
    }
    CHECK(bad == 0);

    const char* fa =
        "#include <stdio.h>\n\n// Frobs foo heartily\nint frobnitz(int foo)\n{\n"
        "    int i;\n    for(i = 0; i < 10; i++)\n    {\n"
        "        printf(\"Your answer is: \");\n        printf(\"%d\\n\", foo);\n"
        "    }\n}\n\nint fact(int n)\n{\n    if(n > 1)\n    {\n"
        "        return fact(n-1) * n;\n    }\n    return 1;\n}\n\n"
        "int main(int argc, char **argv)\n{\n    frobnitz(fact(10));\n}\n";
    const char* fb =
        "#include <stdio.h>\n\nint fib(int n)\n{\n    if(n > 2)\n    {\n"
        "        return fib(n-1) + fib(n-2);\n    }\n    return 1;\n}\n\n"
        "// Frobs foo heartily\nint frobnitz(int foo)\n{\n"
        "    int i;\n    for(i = 0; i < 10; i++)\n    {\n"
        "        printf(\"%d\\n\", foo);\n    }\n}\n\n"
        "int main(int argc, char **argv)\n{\n    frobnitz(fib(10));\n}\n";
    diff_text(d, fa, fb);
    /* fib added (9 lines), the printf taken out, fact taken out (9),
     * main's call changed. */
    CHECK(d.count() == 4);
    CHECK(d.count() == 4 && d[0].an == 0 && d[0].bn == 9 && d[0].a == 2);
    CHECK(d.count() == 4 && d[1].a == 8 && d[1].an == 1 && d[1].bn == 0);
    CHECK(d.count() == 4 && d[2].a == 13 && d[2].an == 9 && d[2].bn == 0);
    CHECK(d.count() == 4 && d[3].an == 1 && d[3].bn == 1);
    d.set_algorithm(tv::MYERS);
    diff_text(d, fa, fb);
    CHECK(d.count() > 4);   /* braces paired across functions */
}

/* The spans of one side of a LineDiff, as "at+n at+n". */
static void spans(const tv::LineDiff& d, bool side_b, char* out)
{
    out[0] = 0;
    long n = side_b ? d.count_b() : d.count_a();
    for (long i = 0; i < n; i++) {
        const tv::Span& s = side_b ? d.b(i) : d.a(i);
        sprintf(out + strlen(out), "%s%lu+%lu", i ? " " : "", (unsigned long)s.at,
                (unsigned long)s.n);
    }
}

static void line_diff(tv::LineDiff& d, const char* a, const char* b, unsigned flags,
                      const char* want_a, const char* want_b, bool whole, int line)
{
    char got[256];
    d.compare(a, strlen(a), b, strlen(b), flags);
    spans(d, false, got);
    check_str(got, want_a, __FILE__, line);
    spans(d, true, got);
    check_str(got, want_b, __FILE__, line);
    check(d.whole() == whole, __FILE__, line, "whole");
}

static void test_inline()
{
    tv::LineDiff d;
    /* One word changed: only its differing bytes. */
    line_diff(d, "    if(n > 1)", "    if(n > 2)", 0, "11+1", "11+1", false, __LINE__);
    line_diff(d, "return fact(n-1) * n;", "return fact(n-1) * m;", 0, "19+1", "19+1", false,
              __LINE__);
    /* A word added: an empty span on the old side is left out. */
    line_diff(d, "int x = 1;", "static int x = 1;", 0, "", "0+7", false, __LINE__);
    /* Two changes far apart stay two; a byte apart, they join. */
    line_diff(d, "alpha = beta + gamma;", "alpha = betb + gammb;", 0, "11+1 19+1", "11+1 19+1",
              false, __LINE__);
    line_diff(d, "call(a,b) + rest_of_line", "call(c,d) + rest_of_line", 0, "5+3", "5+3", false,
              __LINE__);
    /* Mostly changed: the whole line, without its indentation. */
    line_diff(d, "    printf(\"x\");", "    return y;", 0, "4+12", "4+9", true, __LINE__);
    /* Multibyte characters are not cut: \xc3\xa9 and \xc3\xa8 share a
     * byte, and the whole character is marked. */
    line_diff(d, "caf\xc3\xa9 au lait", "caf\xc3\xa8 au lait", 0, "3+2", "3+2", false,
              __LINE__);
    /* White space, as the flags say. */
    line_diff(d, "a  = b;", "a = b;", 0, "2+1", "", false, __LINE__);
    line_diff(d, "a  = b;", "a = b;", tv::IGNORE_SPACE_CHANGE, "", "", false, __LINE__);
    line_diff(d, "a=b;  ", "a = b;", tv::IGNORE_ALL_SPACE, "", "", false, __LINE__);
    line_diff(d, "same", "same", 0, "", "", false, __LINE__);

    /* Pairing: the changed line pairs with its old self, the new one
     * with nothing. */
    tv::Line a[3] = {{"int fact(int n)", 15}, {"    return fact(n-1) * n;", 26}, {"}", 1}};
    tv::Line b[4] = {{"int fib(int n)", 14},
                     {"    printf(\"hello\");", 20},
                     {"    return fib(n-1) * n;", 25},
                     {"}", 1}};
    long* p = tv::pair_lines(a, 3, b, 4);
    CHECK(p[0] == 0 && p[1] == -1 && p[2] == 1 && p[3] == 2);
    free(p);
    /* Nothing alike: nothing pairs. */
    tv::Line c[1] = {{"completely different text", 25}};
    p = tv::pair_lines(c, 1, b + 1, 1);
    CHECK(p[0] == -1);
    free(p);
    CHECK(tv::pair_lines(a, 3, b, 0) == 0);
}

static bool comment_line(const char* s, size_t n, void*)
{
    return n >= 2 && s[0] == '/' && s[1] == '/';
}

/* Case, blank lines, and lines the caller filters. */
static void test_filters()
{
    tv::Diff d;
    diff_text(d, "Hello\nWorld\n", "hello\nWORLD\n", tv::IGNORE_CASE);
    CHECK(d.count() == 0);
    diff_text(d, "Hello\n", "hello \n", tv::IGNORE_CASE);
    CHECK(d.count() == 1);
    diff_text(d, "Hello\n", "hello \n", tv::IGNORE_CASE | tv::IGNORE_TRAILING_SPACE);
    CHECK(d.count() == 0);
    /* A blank line added is a hunk, but ignored; a real change is not. */
    diff_text(d, "a\nb\nc\n", "a\n\nb\nx\n", tv::IGNORE_BLANK_LINES);
    CHECK(d.count() == 2 && d.ignored(0) && !d.ignored(1));
    diff_text(d, "a\nb\nc\n", "a\n\nb\nx\n");
    CHECK(d.count() == 2 && !d.ignored(0) && !d.ignored(1));
    /* A comment changed is ignored with the filter; a hunk with a code
     * line too is not. */
    d.set_filter(comment_line, 0);
    diff_text(d, "x;\n// old\ny;\nz;\n", "x;\n// new\ny;\nw;\n");
    CHECK(d.count() == 2 && d.ignored(0) && !d.ignored(1));
    diff_text(d, "// old\nx;\n", "// new\ny;\n");
    CHECK(d.count() == 1 && !d.ignored(0));
    d.set_filter(0, 0);
    tv::LineDiff l;
    l.compare("Foo(bar)", 8, "foo(BAZ)", 8, tv::IGNORE_CASE);
    CHECK(l.count_a() == 1 && l.a(0).at == 6 && l.a(0).n == 1);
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

/* Three texts merged. */
static char* merge3(const char* base, const char* left, const char* right, int style,
                    long* conflicts, tv::Merge3* keep = 0)
{
    long nb, nl, nr;
    bool e;
    tv::Line* lb = tv::split_lines(base, strlen(base), &nb, &e);
    tv::Line* ll = tv::split_lines(left, strlen(left), &nl, &e);
    tv::Line* lr = tv::split_lines(right, strlen(right), &nr, &e);
    tv::Merge3 own;
    tv::Merge3& m = keep ? *keep : own;
    m.compare(lb, nb, ll, nl, lr, nr);
    static const char* const labels[3] = {"mine", "base", "yours"};
    char* t = tv::merge_text(m.chunks(), m.count(), lb, nb, ll, lr, style, labels, 0);
    if (conflicts)
        *conflicts = m.conflicts();
    free(lb);
    free(ll);
    free(lr);
    return t;
}

static void test_merge()
{
    long k;
    char* t;
    tv::Merge3 m;
    /* Nothing changed. */
    t = merge3("a\nb\n", "a\nb\n", "a\nb\n", tv::MARK_GIT, &k, &m);
    CHECK_STR(t, "a\nb\n");
    CHECK(k == 0 && m.count() == 0);
    free(t);
    /* Changes apart: both taken. */
    t = merge3("1\n2\n3\n4\n5\n", "1\nTWO\n3\n4\n5\n", "1\n2\n3\n4\nFIVE\n",
               tv::MARK_GIT, &k, &m);
    CHECK_STR(t, "1\nTWO\n3\n4\nFIVE\n");
    CHECK(k == 0 && m.count() == 2 && m[0].kind == tv::CHUNK_LEFT && m[1].kind == tv::CHUNK_RIGHT);
    free(t);
    /* The same change on both sides. */
    t = merge3("1\n2\n3\n", "1\nx\n3\n", "1\nx\n3\n", tv::MARK_GIT, &k, &m);
    CHECK_STR(t, "1\nx\n3\n");
    CHECK(k == 0 && m.count() == 1 && m[0].kind == tv::CHUNK_BOTH);
    free(t);
    /* A conflict, in each style. */
    t = merge3("1\n2\n3\n", "1\nL\n3\n", "1\nR\n3\n", tv::MARK_GIT, &k, &m);
    CHECK_STR(t, "1\n<<<<<<< mine\nL\n||||||| base\n2\n=======\nR\n>>>>>>> yours\n3\n");
    CHECK(k == 1 && m[0].base == 1 && m[0].bn == 1 && m[0].left == 1 && m[0].ln == 1);
    free(t);
    t = merge3("1\n2\n3\n", "1\nL\n3\n", "1\nR\n3\n", tv::MARK_GNU, &k);
    CHECK_STR(t, "1\n<<<<<<< mine\nL\n=======\nR\n>>>>>>> yours\n3\n");
    free(t);
    t = merge3("1\n2\n3\n", "1\nL\n3\n", "1\nR\n3\n", tv::MARK_BASE, &k);
    CHECK_STR(t, "1\n2\n3\n");
    free(t);
    /* Changes on adjacent lines touch: one conflict (as diff3). */
    t = merge3("1\n2\n3\n4\n", "1\nL\n3\n4\n", "1\n2\nR\n4\n", tv::MARK_GNU, &k, &m);
    CHECK(k == 1 && m.count() == 1 && m[0].base == 1 && m[0].bn == 2);
    CHECK_STR(t, "1\n<<<<<<< mine\nL\n3\n=======\n2\nR\n>>>>>>> yours\n4\n");
    free(t);
    /* Insertions at the same place conflict; one at the end is kept. */
    t = merge3("a\n", "a\nl\n", "a\nr\n", tv::MARK_GNU, &k);
    CHECK_STR(t, "a\n<<<<<<< mine\nl\n=======\nr\n>>>>>>> yours\n");
    free(t);
    t = merge3("a\nb\n", "x\na\nb\n", "a\nb\ny\n", tv::MARK_GNU, &k);
    CHECK_STR(t, "x\na\nb\ny\n");
    CHECK(k == 0);
    free(t);
    /* Line positions carry past earlier chunks. */
    t = merge3("1\n2\n3\n4\n5\n6\n", "0\n0\n1\n2\n3\n4\n5\n6\n",
               "1\n2\n3\n4\nX\n6\n", tv::MARK_GIT, &k, &m);
    CHECK_STR(t, "0\n0\n1\n2\n3\n4\nX\n6\n");
    CHECK(m.count() == 2 && m[1].base == 4 && m[1].left == 6 && m[1].right == 4);
    free(t);
    /* A chain: a left hunk touching a right one touching another left. */
    t = merge3("1\n2\n3\n4\n5\n", "1\nA\n3\nB\n5\n", "1\n2\nC\n4\n5\n",
               tv::MARK_GNU, &k, &m);
    CHECK(k == 1 && m.count() == 1 && m[0].base == 1 && m[0].bn == 3);
    free(t);
}

/* Random texts merged as GNU diff3 -m -E does. Base lines are unique,
 * so both tools find the same two-way diffs; then any difference is in
 * the merging. */
static void write_file(const char* path, const char* s)
{
    FILE* f = fopen(path, "w");
    if (f) {
        fputs(s, f);
        fclose(f);
    }
}

static void random_side(const long* base, long nb, char* out, long* fresh)
{
    char* p = out;
    for (long i = 0; i < nb; i++) {
        long r = rnd(10);
        if (r == 0)
            continue;   /* deleted */
        if (r == 1)
            p += sprintf(p, "n%ld\n", (*fresh)++);
        if (r == 2) {   /* changed, sometimes the same way on both sides */
            p += sprintf(p, rnd(2) ? "c%ld\n" : "n%ld\n", rnd(2) ? base[i] : (*fresh)++);
            continue;
        }
        p += sprintf(p, "b%ld\n", base[i]);
    }
    if (rnd(5) == 0)
        p += sprintf(p, "e%ld\n", rnd(2));
    *p = 0;
}

static void test_merge_gnu()
{
    FILE* v = popen("diff3 --version 2>/dev/null", "r");
    char line[200] = "";
    if (v) {
        if (!fgets(line, sizeof line, v))
            line[0] = 0;
        pclose(v);
    }
    if (!strstr(line, "GNU")) {
        printf("tv: no GNU diff3, merges not compared\n");
        return;
    }
    const char* tmp = getenv("TMPDIR");
    char dir[400], pb[460], pl[460], pr[460], cmd[1600];
    sprintf(dir, "%s/tv_test_%ld", tmp && *tmp ? tmp : "/tmp", (long)getpid());
    sprintf(pb, "%s/base", dir);
    sprintf(pl, "%s/mine", dir);
    sprintf(pr, "%s/yours", dir);
    sprintf(cmd, "mkdir -p '%s'", dir);
    if (system(cmd) != 0)
        return;
    sprintf(cmd, "diff3 -m -E -L mine -L base -L yours '%s' '%s' '%s'", pl, pb, pr);
    static char b[8000], l[8000], r[8000], gnu[40000];
    int differ = 0, rounds = 400;
    long conflicts = 0;
    for (int round = 0; round < rounds; round++) {
        long base[60], nb = rnd(40), fresh = 1000;
        char* p = b;
        for (long i = 0; i < nb; i++) {
            base[i] = i;
            p += sprintf(p, "b%ld\n", i);
        }
        *p = 0;
        random_side(base, nb, l, &fresh);
        random_side(base, nb, r, &fresh);
        write_file(pb, b);
        write_file(pl, l);
        write_file(pr, r);
        FILE* f = popen(cmd, "r");
        size_t n = f ? fread(gnu, 1, sizeof gnu - 1, f) : 0;
        if (f)
            pclose(f);
        gnu[n] = 0;
        long k;
        char* t = merge3(b, l, r, tv::MARK_GNU, &k);
        conflicts += k;
        if (!t || strcmp(t, gnu) != 0) {
            if (differ++ < 2)
                printf("tv: merge differs from diff3\n--- base\n%s--- mine\n%s--- yours\n%s"
                       "--- diff3\n%s--- tv\n%s",
                       b, l, r, gnu, t ? t : "(null)");
        }
        free(t);
    }
    CHECK(differ == 0);
    CHECK(conflicts > rounds / 4);
    sprintf(cmd, "rm -rf '%s'", dir);
    if (system(cmd) != 0)
        printf("tv: could not remove %s\n", dir);
}

int main()
{
    test_basic();
    test_random();
    test_big();
    test_dense();
    test_histogram();
    test_inline();
    test_filters();
    test_space();
    test_slide();
    test_unified();
    test_merge();
    test_merge_gnu();
    printf("tv: %d checks, %d failures\n", g_checks, g_failures);
    return g_failures ? 1 : 0;
}
