/* Tests for ttrm's directory comparison: two trees made in a temporary
 * directory, compared by each method; the status of files and of the
 * directories above them; exclude patterns, links, a file against a
 * directory, looking again after a change, and cancelling.
 *
 *   ttrm_test_dirscan            the tests
 *   ttrm_test_dirscan -bench N   N files a side (in TMPDIR), timed
 *   ttrm_test_dirscan -cmp A B   two trees compared by each method, timed */
#include "../dirscan.h"
#include "../../../tv/diff.h"

#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/time.h>
#include <unistd.h>
#include <utime.h>

using namespace ttrm;

static int g_checks, g_failures;
static char g_base[1024];

#define CHECK(c) check((c), __FILE__, __LINE__, #c)

static void check(bool ok, const char* file, int line, const char* what)
{
    g_checks++;
    if (!ok) {
        g_failures++;
        printf("%s:%d: failed: %s\n", file, line, what);
    }
}

static double now_s()
{
    struct timeval tv;
    gettimeofday(&tv, 0);
    return tv.tv_sec + tv.tv_usec / 1e6;
}

/* A path under the base. */
static const char* at(const char* rel)
{
    static char buf[4][2048];
    static int k;
    k = (k + 1) & 3;
    snprintf(buf[k], sizeof(buf[k]), "%s/%s", g_base, rel);
    return buf[k];
}

static void mkdirs(const char* rel)
{
    char p[2048];
    snprintf(p, sizeof(p), "%s", at(rel));
    for (char* s = p + strlen(g_base) + 1; *s; s++)
        if (*s == '/') {
            *s = 0;
            mkdir(p, 0755);
            *s = '/';
        }
    mkdir(p, 0755);
}

static void put(const char* rel, const char* text)
{
    char dir[2048];
    snprintf(dir, sizeof(dir), "%s", rel);
    char* sl = strrchr(dir, '/');
    if (sl) {
        *sl = 0;
        mkdirs(dir);
    }
    FILE* f = fopen(at(rel), "wb");
    if (!f) {
        printf("cannot write %s: %s\n", at(rel), strerror(errno));
        exit(1);
    }
    fwrite(text, 1, strlen(text), f);
    fclose(f);
}

static void set_time(const char* rel, long t)
{
    struct utimbuf u;
    u.actime = t;
    u.modtime = t;
    utime(at(rel), &u);
}

static void rm_tree(const char* path)
{
    char cmd[2200];
    snprintf(cmd, sizeof(cmd), "rm -rf '%s'", path);
    if (system(cmd) != 0)
        printf("could not remove %s\n", path);
}

/* The node at rel ("a/b"), or -1. */
static int find(const DirCompare& d, const char* rel)
{
    int i = 0;
    const char* p = rel;
    while (*p) {
        const char* e = strchr(p, '/');
        size_t n = e ? (size_t)(e - p) : strlen(p);
        const Node& nd = d.node(i);
        int hit = -1;
        for (int c = nd.first; nd.first >= 0 && c < nd.first + nd.count; c++)
            if (!(d.node(c).flags & NF_DEAD) && strlen(d.name(c)) == n &&
                strncmp(d.name(c), p, n) == 0)
                hit = c;
        if (hit < 0)
            return -1;
        i = hit;
        p = e ? e + 1 : p + n;
    }
    return i;
}

static int st(const DirCompare& d, const char* rel)
{
    int i = find(d, rel);
    return i < 0 ? -1 : d.status(i);
}

static DirCompare* run(const char* l, const char* r, const DirOptions& o, int* fds)
{
    DirCompare* d = new DirCompare(at(l), at(r), o);
    d->start(fds[1]);
    d->wait(fds[0]);
    return d;
}

static void test_basic(int* fds)
{
    rm_tree(at("a"));
    rm_tree(at("b"));
    put("a/same.txt", "one\ntwo\n");
    put("b/same.txt", "one\ntwo\n");
    put("a/size.txt", "one\n");
    put("b/size.txt", "one\ntwo\n");
    put("a/bytes.txt", "abc\n");
    put("b/bytes.txt", "abd\n");
    put("a/left.txt", "x\n");
    put("b/right.txt", "y\n");
    put("a/empty", "");
    put("b/empty", "");
    put("a/sub/deep/x.c", "int x;\n");
    put("b/sub/deep/x.c", "int x;\n");
    put("a/sub/y.c", "1\n");
    put("b/sub/y.c", "2\n");
    put("a/eq/z", "z\n");
    put("b/eq/z", "z\n");
    put("a/only/a1", "1\n");
    put("a/only/in/a2", "2\n");
    put("a/mix", "file\n");
    put("b/mix/inside", "dir\n");
    put("a/build/out", "1\n");
    put("b/build/out", "2\n");
    put("a/k.o", "1\n");
    put("b/k.o", "2\n");
    mkdirs("a/.git");
    if (symlink("same.txt", at("a/ln1")) != 0 || symlink("same.txt", at("b/ln1")) != 0 ||
        symlink("same.txt", at("a/ln2")) != 0 || symlink("size.txt", at("b/ln2")) != 0)
        printf("could not make links\n");

    DirOptions o;
    o.exclude = ".git build build-* *.o";
    DirCompare* d = run("a", "b", o, fds);
    CHECK(d->outstanding() == 0);
    CHECK(st(*d, "same.txt") == ST_SAME);
    CHECK(st(*d, "size.txt") == ST_DIFFERS);
    CHECK(st(*d, "bytes.txt") == ST_DIFFERS);
    CHECK(st(*d, "left.txt") == ST_LEFT);
    CHECK(st(*d, "right.txt") == ST_RIGHT);
    CHECK(st(*d, "empty") == ST_SAME);
    CHECK(st(*d, "sub/deep/x.c") == ST_SAME);
    CHECK(st(*d, "sub/deep") == ST_SAME);
    CHECK(st(*d, "sub/y.c") == ST_DIFFERS);
    CHECK(st(*d, "sub") == ST_DIFFERS);
    CHECK(st(*d, "eq") == ST_SAME);
    CHECK(st(*d, "only") == ST_LEFT);
    CHECK(st(*d, "only/in/a2") == ST_LEFT);
    CHECK(st(*d, "mix") == ST_DIFFERS);
    CHECK(st(*d, "mix/inside") == ST_RIGHT);
    CHECK(find(*d, "build") < 0);
    CHECK(find(*d, "k.o") < 0);
    CHECK(find(*d, ".git") < 0);
    CHECK(st(*d, "ln1") == ST_SAME);
    CHECK(st(*d, "ln2") == ST_DIFFERS);
    CHECK(d->status(0) == ST_DIFFERS);
    /* Directories come first, then files, each in name order. */
    const Node& root = d->node(0);
    bool dirs = true, order = true;
    for (int c = root.first; c < root.first + root.count; c++) {
        if (!d->is_dir(c))
            dirs = false;
        else if (!dirs)
            order = false;
        if (c > root.first && d->is_dir(c) == d->is_dir(c - 1) &&
            strcmp(d->name(c - 1), d->name(c)) >= 0)
            order = false;
    }
    CHECK(order);
    CHECK(d->count(ST_SAME) == 5);      /* same, empty, x.c, z, ln1 */
    CHECK(d->count(ST_LEFT) == 3);      /* left.txt, a1, a2 */
    CHECK(d->count(ST_RIGHT) == 2);     /* right.txt, inside */
    CHECK(strcmp(d->rel(find(*d, "sub/deep/x.c")).c_str(), "sub/deep/x.c") == 0);

    /* Copy y.c across and look again: the directory is the same now. */
    put("b/sub/y.c", "1\n");
    d->refresh(find(*d, "sub/y.c"));
    d->wait(fds[0]);
    CHECK(st(*d, "sub/y.c") == ST_SAME);
    CHECK(st(*d, "sub") == ST_SAME);
    /* Delete the left-only file: its row goes. */
    unlink(at("a/left.txt"));
    d->refresh(find(*d, "left.txt"));
    d->wait(fds[0]);
    CHECK(find(*d, "left.txt") < 0);
    CHECK(d->count(ST_LEFT) == 2);
    /* A directory looked at again is read again. */
    put("b/only/a1", "1\n");
    put("b/only/in/a2", "2\n");
    d->refresh(find(*d, "only"));
    d->wait(fds[0]);
    CHECK(st(*d, "only") == ST_SAME);
    CHECK(st(*d, "only/in/a2") == ST_SAME);
    CHECK(d->count(ST_LEFT) == 0);
    delete d;

    /* Quick: size and time. */
    o.method = DM_QUICK;
    set_time("a/same.txt", 1000000000);
    set_time("b/same.txt", 1000000060);
    set_time("a/bytes.txt", 1000000000);
    set_time("b/bytes.txt", 1000000000);
    d = run("a", "b", o, fds);
    CHECK(st(*d, "same.txt") == ST_DIFFERS);
    CHECK(st(*d, "bytes.txt") == ST_SAME);
    delete d;
}

static void test_text(int* fds)
{
    rm_tree(at("a"));
    rm_tree(at("b"));
    put("a/crlf.txt", "one\ntwo\n");
    put("b/crlf.txt", "one\r\ntwo\r\n");
    put("a/trail.txt", "one  \ntwo\n");
    put("b/trail.txt", "one\ntwo\n");
    put("a/blank.txt", "one\n\ntwo\n");
    put("b/blank.txt", "one\ntwo\n");
    put("a/eol.txt", "one\ntwo\n");
    put("b/eol.txt", "one\ntwo");
    put("a/case.txt", "One\n");
    put("b/case.txt", "one\n");
    DirOptions o;
    o.method = DM_TEXT;
    o.flags = tv::IGNORE_TRAILING_SPACE;
    DirCompare* d = run("a", "b", o, fds);
    CHECK(st(*d, "crlf.txt") == ST_SAME);
    CHECK(st(*d, "trail.txt") == ST_SAME);
    CHECK(st(*d, "blank.txt") == ST_DIFFERS);
    CHECK(st(*d, "eol.txt") == ST_SAME);
    CHECK(st(*d, "case.txt") == ST_DIFFERS);
    delete d;
    o.flags = tv::IGNORE_TRAILING_SPACE | tv::IGNORE_BLANK_LINES | tv::IGNORE_CASE;
    d = run("a", "b", o, fds);
    CHECK(st(*d, "blank.txt") == ST_SAME);
    CHECK(st(*d, "case.txt") == ST_SAME);
    delete d;
    o.method = DM_CONTENT;
    d = run("a", "b", o, fds);
    CHECK(st(*d, "crlf.txt") == ST_DIFFERS);
    CHECK(st(*d, "trail.txt") == ST_DIFFERS);
    delete d;
}

static void test_errors(int* fds)
{
    rm_tree(at("a"));
    rm_tree(at("b"));
    put("a/locked/f", "1\n");
    put("b/locked/f", "1\n");
    put("a/ok", "1\n");
    put("b/ok", "1\n");
    chmod(at("a/locked"), 0);
    DirOptions o;
    DirCompare* d = run("a", "b", o, fds);
    if (geteuid() != 0) {
        CHECK(st(*d, "locked") == ST_ERROR);
        CHECK(d->node(find(*d, "locked")).side[0].err == EACCES);
        CHECK(d->status(0) == ST_DIFFERS);
    }
    CHECK(st(*d, "ok") == ST_SAME);
    delete d;
    chmod(at("a/locked"), 0755);
    /* A side that does not exist. */
    d = run("a", "nothere", o, fds);
    CHECK(d->status(0) == ST_LEFT);
    delete d;
}

/* Many files; cancel half way. */
static void test_cancel(int* fds)
{
    rm_tree(at("a"));
    rm_tree(at("b"));
    char rel[64];
    for (int i = 0; i < 400; i++) {
        snprintf(rel, sizeof(rel), "a/d%d/f%d", i % 20, i);
        put(rel, "same\n");
        rel[0] = 'b';
        put(rel, i % 7 ? "same\n" : "diff\n");
    }
    DirOptions o;
    DirCompare* d = run("a", "b", o, fds);
    CHECK(d->count(ST_SAME) == 400 - 58);
    CHECK(d->count(ST_DIFFERS) == 58);
    CHECK(d->node(0).differ == 58);
    delete d;
    /* Cancel at once: nothing is outstanding, and the rows stay. */
    d = new DirCompare(at("a"), at("b"), o);
    d->start(fds[1]);
    d->cancel();
    d->wait(fds[0]);
    CHECK(d->outstanding() == 0);
    CHECK(d->cancelled());
    /* Looking again still works after a cancel. */
    d->refresh(0);
    d->wait(fds[0]);
    CHECK(d->count(ST_DIFFERS) == 58);
    delete d;
    /* Delete while the threads run. */
    d = new DirCompare(at("a"), at("b"), o);
    d->start(fds[1]);
    delete d;
    char buf[256];
    while (read(fds[0], buf, sizeof(buf)) > 0) {
    }
}

static void bench(int n, int* fds)
{
    rm_tree(at("a"));
    rm_tree(at("b"));
    double t = now_s();
    char rel[128];
    for (int i = 0; i < n; i++) {
        snprintf(rel, sizeof(rel), "a/d%d/e%d/f%d.txt", i % 97, i % 13, i);
        put(rel, "some text that is the same on both sides\n");
        rel[0] = 'b';
        put(rel, i % 100 ? "some text that is the same on both sides\n"
                         : "some text that is not the same on both sides\n");
    }
    printf("made 2 x %d files in %.2f s\n", n, now_s() - t);
    for (int m = 0; m < 2; m++) {
        DirOptions o;
        o.method = m == 0 ? DM_QUICK : DM_CONTENT;
        t = now_s();
        DirCompare* d = run("a", "b", o, fds);
        printf("%s: %.3f s, %d threads, %d nodes, %ld differ, %ld same\n",
               m == 0 ? "quick" : "content", now_s() - t, d->threads(), d->nodes(),
               d->count(ST_DIFFERS), d->count(ST_SAME));
        delete d;
    }
}

static void compare_trees(const char* a, const char* b, int* fds)
{
    for (int m = 0; m < 2; m++) {
        DirOptions o;
        o.method = m == 0 ? DM_QUICK : DM_CONTENT;
        double t = now_s();
        DirCompare* d = new DirCompare(a, b, o);
        d->start(fds[1]);
        d->wait(fds[0]);
        printf("%s: %.3f s, %d threads, %d nodes, %ld differ, %ld same, %ld left, %ld right\n",
               m == 0 ? "quick" : "content", now_s() - t, d->threads(), d->nodes(),
               d->count(ST_DIFFERS), d->count(ST_SAME), d->count(ST_LEFT), d->count(ST_RIGHT));
        delete d;
    }
}

int main(int argc, char** argv)
{
    const char* tmp = getenv("TMPDIR");
    /* IRIX has no mkdtemp. */
    snprintf(g_base, sizeof(g_base), "%s/ttrm_dirscan_%ld", tmp && *tmp ? tmp : "/tmp",
             (long)getpid());
    if (mkdir(g_base, 0700) != 0) {
        printf("cannot make %s\n", g_base);
        return 1;
    }
    int fds[2];
    if (pipe(fds) != 0)
        return 1;
    fcntl(fds[0], F_SETFL, O_NONBLOCK);
    if (argc == 4 && strcmp(argv[1], "-cmp") == 0) {
        rm_tree(g_base);
        compare_trees(argv[2], argv[3], fds);
        return 0;
    }
    if (argc == 3 && strcmp(argv[1], "-bench") == 0) {
        bench(atoi(argv[2]), fds);
    } else {
        test_basic(fds);
        test_text(fds);
        test_errors(fds);
        test_cancel(fds);
        printf("ttrm dirscan: %d checks, %d failures\n", g_checks, g_failures);
    }
    rm_tree(g_base);
    return g_failures ? 1 : 0;
}
