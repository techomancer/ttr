/* Tests for ttrm's row map: rows of equal stretches and hunks, fillers,
 * lines of a changed block lined up by how alike they are, the way back
 * from a line to its row, and moving between differences. */
#include "../map3.h"
#include "../rediff.h"
#include "../rowmap.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int g_checks, g_failures;

#define CHECK(c) check((c), __FILE__, __LINE__, #c)

static void check(bool ok, const char* file, int line, const char* what)
{
    g_checks++;
    if (!ok) {
        g_failures++;
        printf("%s:%d: failed: %s\n", file, line, what);
    }
}

struct Pair {
    tv::Line* a;
    tv::Line* b;
    long na, nb;
    tv::Diff d;
    ttrm::RowMap m;
};

static void compare(Pair& p, const char* a, const char* b, bool pair_lines = true)
{
    bool e;
    p.a = tv::split_lines(a, strlen(a), &p.na, &e);
    p.b = tv::split_lines(b, strlen(b), &p.nb, &e);
    p.d.compare_lines(p.a, p.na, p.b, p.nb);
    p.m.build(p.d.hunks(), p.d.count(), 0, pair_lines ? p.a : 0, p.na, pair_lines ? p.b : 0,
              p.nb);
}

static void release(Pair& p)
{
    free(p.a);
    free(p.b);
}

/* The rows as "left right" line numbers, '-' for a filler, one row a
 * line. */
static void rows_of(const ttrm::RowMap& m, char* out, size_t cap)
{
    size_t k = 0;
    out[0] = 0;
    for (long r = 0; r < m.rows() && k + 40 < cap; r++) {
        long l = m.line(ttrm::LEFT, r), rr = m.line(ttrm::RIGHT, r);
        char a[20], b[20];
        if (l < 0)
            strcpy(a, "-");
        else
            sprintf(a, "%ld", l);
        if (rr < 0)
            strcpy(b, "-");
        else
            sprintf(b, "%ld", rr);
        k += (size_t)sprintf(out + k, "%s %s\n", a, b);
    }
}

/* Every line of each side on exactly one row, in order; the way back
 * from the line gives the row; equal rows hold equal text. */
static bool consistent(const Pair& p)
{
    const ttrm::RowMap& m = p.m;
    long next[2] = { 0, 0 };
    for (long r = 0; r < m.rows(); r++) {
        bool any = false;
        for (int s = 0; s < 2; s++) {
            long l = m.line(s, r);
            if (l < 0)
                continue;
            any = true;
            if (l != next[s] || m.row_of(s, l) != r)
                return false;
            next[s]++;
        }
        if (!any)
            return false;
        if (m.hunk_at(r) < 0) {
            long l = m.line(ttrm::LEFT, r), rr = m.line(ttrm::RIGHT, r);
            if (l < 0 || rr < 0 || p.a[l].n != p.b[rr].n || memcmp(p.a[l].s, p.b[rr].s, p.a[l].n) != 0)
                return false;
        }
    }
    return next[0] == p.na && next[1] == p.nb;
}

static void test_basic()
{
    char buf[2000];
    Pair p;
    compare(p, "a\nb\nc\nd\n", "a\nb\nc\nd\n");
    CHECK(p.m.rows() == 4 && p.m.hunks() == 0);
    CHECK(consistent(p));
    release(p);

    Pair q;
    compare(q, "a\nb\nc\n", "a\nX\nb\nc\n");
    rows_of(q.m, buf, sizeof(buf));
    CHECK(strcmp(buf, "0 0\n- 1\n1 2\n2 3\n") == 0);
    CHECK(q.m.hunks() == 1 && q.m.hunk_row(0) == 1 && q.m.hunk_rows(0) == 1);
    CHECK(q.m.hunk_at(1) == 0 && q.m.hunk_at(0) == -1 && q.m.hunk_at(2) == -1);
    CHECK(q.m.row_of(ttrm::RIGHT, 1) == 1 && q.m.row_of(ttrm::LEFT, 1) == 2);
    CHECK(consistent(q));
    release(q);

    Pair r;
    compare(r, "a\nb\nc\n", "a\nc\n");
    rows_of(r.m, buf, sizeof(buf));
    CHECK(strcmp(buf, "0 0\n1 -\n2 1\n") == 0);
    CHECK(consistent(r));
    release(r);

    /* Additions at the start and the end. */
    Pair s;
    compare(s, "b\n", "a\nb\nc\n");
    rows_of(s.m, buf, sizeof(buf));
    CHECK(strcmp(buf, "- 0\n0 1\n- 2\n") == 0);
    CHECK(consistent(s));
    CHECK(s.m.row_of(ttrm::LEFT, 1) == -1 && s.m.row_of(ttrm::RIGHT, 3) == -1);
    release(s);

    /* Empty sides. */
    Pair t;
    compare(t, "", "a\nb\n");
    rows_of(t.m, buf, sizeof(buf));
    CHECK(strcmp(buf, "- 0\n- 1\n") == 0);
    CHECK(consistent(t));
    release(t);
}

static void test_pairing()
{
    char buf[2000];
    /* One line changed, one added after it: the changed line pairs with
     * its old self, the new one gets a filler. */
    Pair p;
    compare(p, "x\nint count = 0;\ny\n", "x\nint count = 1;\nreturn count;\ny\n");
    rows_of(p.m, buf, sizeof(buf));
    CHECK(strcmp(buf, "0 0\n1 1\n- 2\n2 3\n") == 0);
    CHECK(consistent(p));
    release(p);

    /* The new line inserted before the changed one: pairing finds the
     * changed line on the second row, where position alone would put
     * it on the first. */
    Pair q;
    compare(q, "x\nint count = 0;\ny\n", "x\nreturn 42;\nint count = 1;\ny\n");
    rows_of(q.m, buf, sizeof(buf));
    CHECK(strcmp(buf, "0 0\n- 1\n1 2\n2 3\n") == 0);
    CHECK(consistent(q));
    release(q);

    Pair r;
    compare(r, "x\nint count = 0;\ny\n", "x\nreturn 42;\nint count = 1;\ny\n", false);
    rows_of(r.m, buf, sizeof(buf));
    CHECK(strcmp(buf, "0 0\n1 1\n- 2\n2 3\n") == 0);
    CHECK(consistent(r));
    release(r);

    /* Lines alike in nothing go side by side. */
    Pair s;
    compare(s, "a\nfoo\nbar\nz\n", "a\nqqq\nz\n");
    rows_of(s.m, buf, sizeof(buf));
    CHECK(strcmp(buf, "0 0\n1 1\n2 -\n3 2\n") == 0);
    CHECK(consistent(s));
    release(s);
}

static void test_navigation()
{
    Pair p;
    compare(p, "a\nb\nc\nd\ne\nf\ng\n", "a\nB\nc\nd\nE\nf\ng\nh\n");
    CHECK(p.m.hunks() == 3);
    CHECK(p.m.next_hunk(0) == 0 && p.m.next_hunk(1) == 0 && p.m.next_hunk(2) == 1);
    CHECK(p.m.prev_hunk(1) == -1 && p.m.prev_hunk(2) == 0 && p.m.prev_hunk(100) == 2);
    CHECK(p.m.next_hunk(100) == -1);
    CHECK(p.m.counted() == 3);
    CHECK(consistent(p));
    release(p);

    /* Ignored hunks are skipped. */
    tv::Hunk h[2] = { { 1, 1, 1, 1 }, { 3, 1, 3, 1 } };
    unsigned char ign[2] = { 1, 0 };
    ttrm::RowMap m;
    m.build(h, 2, ign, 0, 5, 0, 5);
    CHECK(m.counted() == 1 && m.next_hunk(0) == 1 && m.prev_hunk(5) == 1 && m.prev_hunk(3) == -1);
}

static void test_plain()
{
    ttrm::RowMap m;
    m.plain(3, 5);
    CHECK(m.rows() == 5 && m.is_plain());
    CHECK(m.line(ttrm::LEFT, 2) == 2 && m.line(ttrm::LEFT, 3) == -1 && m.line(ttrm::RIGHT, 4) == 4);
    CHECK(m.row_of(ttrm::RIGHT, 4) == 4 && m.row_of(ttrm::LEFT, 3) == -1);
    CHECK(m.hunk_at(1) == -1 && m.next_hunk(0) == -1);
}

/* Random texts over a few distinct lines, so they have much in common. */
static void test_random()
{
    srand(7);
    static char a[20000], b[20000];
    const char* words[] = { "alpha", "beta", "gamma", "delta beta", "alpha gamma", "x", "" };
    for (int round = 0; round < 300; round++) {
        size_t ka = 0, kb = 0;
        int n = rand() % 60;
        for (int i = 0; i < n; i++) {
            const char* w = words[rand() % 7];
            int r = rand() % 10;
            if (r != 0)
                ka += (size_t)sprintf(a + ka, "%s\n", w);
            if (r != 1)
                kb += (size_t)sprintf(b + kb, "%s%s\n", w, r == 2 ? "!" : "");
        }
        a[ka] = b[kb] = 0;
        Pair p;
        compare(p, a, b, round % 2 == 0);
        CHECK(consistent(p));
        long rows = 0;
        for (long i = 0; i < p.m.hunks(); i++)
            rows += p.m.hunk_rows(i);
        CHECK(rows + (p.na - p.d.deleted()) == p.m.rows());
        release(p);
    }
}

/* ---- comparing again after an edit ---- */

class TestLines : public ttrm::RowLines {
public:
    const char** l[2];
    void get(int side, long from, long n, tv::Line* out) const
    {
        for (long i = 0; i < n; i++) {
            out[i].s = l[side][from + i];
            out[i].n = strlen(out[i].s);
        }
    }
};

/* The hunks turn a into b: between them the lines are equal. */
static bool valid(const tv::Hunk* h, long nh, const char** a, long na, const char** b, long nb)
{
    long x = 0, y = 0;
    for (long i = 0; i <= nh; i++) {
        long ha = i < nh ? h[i].a : na, hb = i < nh ? h[i].b : nb;
        if (ha < x || hb < y || ha - x != hb - y)
            return false;
        for (; x < ha; x++, y++)
            if (strcmp(a[x], b[y]) != 0)
                return false;
        if (i < nh) {
            if (h[i].an < 0 || h[i].bn < 0 || (h[i].an == 0 && h[i].bn == 0))
                return false;
            x += h[i].an;
            y += h[i].bn;
            if (x > na || y > nb)
                return false;
        }
    }
    return x == na && y == nb;
}

static void test_rediff()
{
    static const char* words[] = { "a", "b", "c", "d", "e", "f", "" };
    srand(11);
    const char* doc[2][400];
    const char* old[400];
    for (int round = 0; round < 2000; round++) {
        long n[2];
        n[0] = rand() % 120;
        n[1] = 0;
        for (long i = 0; i < n[0]; i++)
            doc[0][i] = words[rand() % 7];
        /* The right side: the left one with some changes. */
        for (long i = 0; i < n[0]; i++) {
            int r = rand() % 10;
            if (r == 0)
                continue;
            if (r == 1)
                doc[1][n[1]++] = words[rand() % 7];
            doc[1][n[1]++] = r == 2 ? words[rand() % 7] : doc[0][i];
        }
        TestLines tl;
        tl.l[0] = doc[0];
        tl.l[1] = doc[1];
        tv::Line* la = (tv::Line*)malloc((size_t)(n[0] + 1) * sizeof(tv::Line));
        tv::Line* lb = (tv::Line*)malloc((size_t)(n[1] + 1) * sizeof(tv::Line));
        tl.get(0, 0, n[0], la);
        tl.get(1, 0, n[1], lb);
        tv::Diff d;
        d.compare_lines(la, n[0], lb, n[1]);
        ttrm::RowMap m;
        m.build(d.hunks(), d.count(), 0, &tl, n[0], n[1]);
        free(la);
        free(lb);
        /* An edit: lines f .. f+k-1 of a side become j new ones. */
        int s = rand() % 2;
        long f = n[s] ? rand() % (n[s] + 1) : 0;
        long k = rand() % 4;
        if (f + k > n[s])
            k = n[s] - f;
        long j = rand() % 4;
        if (n[s] - k + j > 390)
            j = 0;
        memcpy(old, doc[s], (size_t)n[s] * sizeof(char*));
        long o = 0;
        for (long i = 0; i < f; i++)
            doc[s][o++] = old[i];
        for (long i = 0; i < j; i++)
            doc[s][o++] = words[rand() % 7];
        for (long i = f + k; i < n[s]; i++)
            doc[s][o++] = old[i];
        n[s] = o;
        ttrm::Edit e;
        e.side = s;
        e.first = f;
        e.old_end = f + k;
        e.new_end = f + j;
        ttrm::Options opt;
        opt.flags = 0;
        opt.algorithm = rand() % 2 ? tv::MYERS : tv::HISTOGRAM;
        long budget = rand() % 3 ? 100000 : rand() % 20;
        tv::Hunk* h;
        unsigned char* ign;
        long nh;
        bool failed;
        ttrm::Reuse reuse;
        bool exact = ttrm::rediff(m, e, tl, opt, budget, &h, &ign, &nh, &failed, &reuse);
        CHECK(!failed);
        CHECK(exact || budget < 100000);
        CHECK(valid(h, nh, doc[0], n[0], doc[1], n[1]));
        ttrm::RowMap m2, m3;
        CHECK(m2.build(h, nh, ign, &tl, n[0], n[1], &reuse));
        CHECK(m2.rows() >= (n[0] > n[1] ? n[0] : n[1]));
        /* The rows copied from the old map are the rows a new layout
         * gives. */
        CHECK(m3.build(h, nh, ign, &tl, n[0], n[1]));
        bool same = m2.rows() == m3.rows();
        for (long r = 0; same && r < m2.rows(); r++)
            same = m2.line(0, r) == m3.line(0, r) && m2.line(1, r) == m3.line(1, r);
        for (int sd = 0; sd < 2; sd++)
            for (long l = 0; same && l < n[sd]; l++)
                same = m2.row_of(sd, l) == m3.row_of(sd, l);
        CHECK(same);
        free(h);
        free(ign);
    }
}

/* Three-way rows: random others against a random merged text. */
static unsigned long g_seed3 = 777;
static long rnd3(long n)
{
    g_seed3 = g_seed3 * 1103515245UL + 12345UL;
    return (long)((g_seed3 >> 16) % (unsigned long)n);
}

static void random_text(char* out, long* n, const char* from, long nfrom)
{
    /* Lines of from (one letter each), some taken out, changed or added. */
    char* p = out;
    long k = 0;
    for (long i = 0; i < nfrom; i++) {
        long r = rnd3(6);
        if (r == 0)
            continue;
        if (r == 1) {
            *p++ = (char)('a' + rnd3(8));
            *p++ = '\n';
            k++;
        }
        *p++ = r == 2 ? (char)('a' + rnd3(8)) : from[2 * i];
        *p++ = '\n';
        k++;
    }
    if (rnd3(3) == 0) {
        *p++ = (char)('a' + rnd3(8));
        *p++ = '\n';
        k++;
    }
    *p = 0;
    *n = k;
}

static void test_map3()
{
    int bad_lines = 0, bad_pairs = 0, bad_eq = 0, bad_groups = 0, built = 0;
    for (int round = 0; round < 2000; round++) {
        char merged[200], other[3][400];
        long nm = rnd3(40), i;
        for (i = 0; i < nm; i++) {
            merged[2 * i] = (char)('a' + rnd3(8));
            merged[2 * i + 1] = '\n';
        }
        merged[2 * nm] = 0;
        Pair pr[3];
        const ttrm::RowMap* maps[ttrm::P_COUNT];
        static const int pane[3] = { ttrm::P_LEFT, ttrm::P_RIGHT, ttrm::P_BASE };
        for (int x = 0; x < 3; x++) {
            long n;
            if (round % 5 == x)
                strcpy(other[x], merged);
            else
                random_text(other[x], &n, merged, nm);
            compare(pr[x], other[x], merged);
            maps[pane[x]] = &pr[x].m;
        }
        maps[ttrm::P_MERGED] = 0;
        ttrm::Map3 m;
        if (!m.build(maps))
            continue;
        built++;
        const tv::Line* text[ttrm::P_COUNT];
        text[ttrm::P_MERGED] = pr[0].b;
        for (int x = 0; x < 3; x++)
            text[pane[x]] = pr[x].a;
        /* Each pane's lines once each, in order, and back again. */
        for (int p = 0; p < ttrm::P_COUNT; p++) {
            long next = 0;
            long n = p == ttrm::P_MERGED ? pr[0].nb : pr[p == ttrm::P_LEFT ? 0 : p == ttrm::P_RIGHT ? 1 : 2].na;
            for (long r = 0; r < m.rows(); r++) {
                long l = m.line(p, r);
                if (l < 0)
                    continue;
                if (l != next++ || m.row_of(p, l) != r)
                    bad_lines++;
            }
            if (next != n || m.lines(p) != n)
                bad_lines++;
        }
        /* Each other's pairs with the merged text are its map's. */
        for (int x = 0; x < 3; x++) {
            const ttrm::RowMap& rm = pr[x].m;
            long k = 0;
            for (long r = 0; r < m.rows(); r++) {
                long a = m.line(pane[x], r), b = m.line(ttrm::P_MERGED, r);
                if (a < 0 || b < 0)
                    continue;
                while (k < rm.rows() && (rm.line(ttrm::LEFT, k) < 0 || rm.line(ttrm::RIGHT, k) < 0))
                    k++;
                if (k >= rm.rows() || rm.line(ttrm::LEFT, k) != a || rm.line(ttrm::RIGHT, k) != b)
                    bad_pairs++;
                k++;
            }
        }
        /* Rows outside groups: the same line everywhere. Groups: their
         * rows, flags and lines. */
        for (long r = 0; r < m.rows(); r++) {
            long g = m.group_at(r);
            if (g >= 0) {
                if (r < m.group_row(g) || r >= m.group_row(g) + m.group_rows(g) || !m.flags(r))
                    bad_groups++;
                continue;
            }
            if (m.flags(r))
                bad_eq++;
            long b = m.line(ttrm::P_MERGED, r);
            for (int p = 0; p < ttrm::P_COUNT; p++) {
                long l = m.line(p, r);
                if (l < 0 || b < 0 || text[p][l].n != text[ttrm::P_MERGED][b].n ||
                    memcmp(text[p][l].s, text[ttrm::P_MERGED][b].s, text[p][l].n) != 0)
                    bad_eq++;
            }
        }
        for (long g = 0; g < m.groups(); g++) {
            long r0 = m.group_row(g), n = m.group_rows(g);
            unsigned f = 0;
            if (n < 1 || m.group_from(r0) != g || m.group_from(r0 + n - 1) != g ||
                (g > 0 && m.group_row(g - 1) + m.group_rows(g - 1) >= r0))
                bad_groups++;
            for (long r = r0; r < r0 + n; r++)
                f |= m.flags(r);
            if (f != m.group_flags(g))
                bad_groups++;
            for (int p = 0; p < ttrm::P_COUNT; p++) {
                long first, count, k = 0, want = -1;
                m.group_lines(g, p, &first, &count);
                for (long r = r0; r < r0 + n; r++)
                    if (m.line(p, r) >= 0) {
                        if (want < 0)
                            want = m.line(p, r);
                        k++;
                    }
                if (k != count || (k > 0 && want != first))
                    bad_groups++;
            }
        }
        for (int x = 0; x < 3; x++)
            release(pr[x]);
    }
    CHECK(built == 2000);
    CHECK(bad_lines == 0);
    CHECK(bad_pairs == 0);
    CHECK(bad_eq == 0);
    CHECK(bad_groups == 0);
}

int main()
{
    test_rediff();
    test_basic();
    test_pairing();
    test_navigation();
    test_plain();
    test_random();
    test_map3();
    printf("ttrm rowmap: %d checks, %d failures\n", g_checks, g_failures);
    return g_failures ? 1 : 0;
}
