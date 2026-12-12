#include "compare.h"

#include "../../te/file.h"
#include "../../tv/diff.h"

#include <errno.h>
#include <fcntl.h>
#include <pthread.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/time.h>
#include <unistd.h>

namespace {

char* copy(const char* s)
{
    size_t n = strlen(s);
    char* p = (char*)malloc(n + 1);
    if (p)
        memcpy(p, s, n + 1);
    return p;
}

double now()
{
    struct timeval tv;
    gettimeofday(&tv, 0);
    return (double)tv.tv_sec + (double)tv.tv_usec / 1e6;
}

/* The first 8,000 bytes look binary (te::looks_binary). */
bool binary_file(const char* path)
{
    int fd = open(path, O_RDONLY);
    if (fd < 0)
        return false;
    char buf[8000];
    size_t n = 0;
    while (n < sizeof(buf)) {
        ssize_t k = read(fd, buf + n, sizeof(buf) - n);
        if (k < 0 && errno == EINTR)
            continue;
        if (k <= 0)
            break;
        n += (size_t)k;
    }
    close(fd);
    return te::looks_binary(buf, n);
}

} /* namespace */

extern "C" {
static void* ttrm_job_main(void* p)
{
    ((ttrm::Job*)p)->run();
    return 0;
}
}

namespace ttrm {

long compared_lines(const te::Document& d)
{
    long n = d.lines();
    if (n > 0 && d.length(n - 1) == 0)
        n--;
    return n;
}

Stamp stamp_of(const char* path)
{
    Stamp s;
    struct stat st;
    if (path && stat(path, &st) == 0) {
        s.exists = true;
        s.mtime = st.st_mtime;
        s.size = (long)st.st_size;
    }
    return s;
}

Job::Job(const Options& o)
    : binary(false), same(false), differ_at(-1), exact(true), seconds(0), kept_(0), nkept_(0),
      opt_(o), fd_(-1), cancelled_(0), ended_(false)
{
    for (int s = 0; s < 2; s++) {
        err[s] = 0;
        missing[s] = false;
        path_[s] = 0;
        doc_[s] = 0;
        taken_[s] = false;
        text_[s] = 0;
        line_[s] = 0;
        lines_[s] = 0;
    }
}

Job::~Job()
{
    for (int s = 0; s < 2; s++) {
        free(path_[s]);
        if (!taken_[s])
            delete doc_[s];
        free(text_[s]);
        free(line_[s]);
    }
    for (int i = 0; i < nkept_; i++)
        delete kept_[i];
    free(kept_);
}

bool Job::load(int side, const char* path)
{
    path_[side] = copy(path);
    return path_[side] != 0;
}

bool Job::snapshot(int side, const te::Document& d)
{
    long n = compared_lines(d);
    size_t bytes = 0;
    for (long i = 0; i < n; i++)
        bytes += d.length(i);
    text_[side] = (char*)malloc(bytes + 1);
    line_[side] = (tv::Line*)malloc((size_t)(n > 0 ? n : 1) * sizeof(tv::Line));
    if (!text_[side] || !line_[side])
        return false;
    size_t at = 0;
    for (long i = 0; i < n; i++) {
        size_t k = d.length(i);
        memcpy(text_[side] + at, d.line(i), k);
        line_[side][i].s = text_[side] + at;
        line_[side][i].n = k;
        at += k;
    }
    lines_[side] = n;
    return true;
}

te::Document* Job::take(int side)
{
    if (!doc_[side] || taken_[side])
        return 0;
    taken_[side] = true;
    return doc_[side];
}

void Job::keep(te::Document* d)
{
    te::Document** p = (te::Document**)realloc(kept_, (size_t)(nkept_ + 1) * sizeof(*p));
    if (!p)
        return;     /* leaked, rather than freed while the thread reads it */
    kept_ = p;
    kept_[nkept_++] = d;
}

bool Job::start(int fd)
{
    fd_ = fd;
    pthread_t t;
    pthread_attr_t a;
    pthread_attr_init(&a);
    pthread_attr_setdetachstate(&a, PTHREAD_CREATE_DETACHED);
    /* IRIX's default stack is small for a thread that recurses (tv's
     * search does, a little). */
    pthread_attr_setstacksize(&a, 1024 * 1024);
    bool ok = pthread_create(&t, &a, ttrm_job_main, this) == 0;
    pthread_attr_destroy(&a);
    if (!ok)
        fd_ = -1;
    return ok;
}

void Job::post(int stage)
{
    if (fd_ < 0)
        return;
    Message m;
    m.job = this;
    m.stage = stage;
    /* Smaller than PIPE_BUF: written whole. */
    while (write(fd_, &m, sizeof(m)) < 0 && errno == EINTR) {
    }
}

void Job::compare_binary()
{
    char* d[2] = { 0, 0 };
    size_t n[2] = { 0, 0 };
    for (int s = 0; s < 2; s++) {
        stamp[s] = stamp_of(path_[s]);
        err[s] = te::read_file(path_[s], &d[s], &n[s], 0);
    }
    if (!err[0] && !err[1]) {
        size_t k = n[0] < n[1] ? n[0] : n[1];
        size_t i = 0;
        while (i < k && d[0][i] == d[1][i])
            i++;
        same = n[0] == n[1] && i == k;
        differ_at = same ? -1 : (long)i;
    }
    free(d[0]);
    free(d[1]);
}

void Job::run()
{
    double t0 = now();
    /* Binary files are only compared as files, both read. */
    binary = path_[0] && path_[1] && (binary_file(path_[0]) || binary_file(path_[1]));
    if (binary) {
        compare_binary();
        post(STAGE_LOADED);
        seconds = now() - t0;
        post(STAGE_DONE);
        return;
    }
    for (int s = 0; s < 2; s++) {
        if (!path_[s])
            continue;
        doc_[s] = new te::Document;
        stamp[s] = stamp_of(path_[s]);
        err[s] = te::load_file(*doc_[s], path_[s], 0);
        if (err[s] == ENOENT) {
            err[s] = 0;     /* a side that does not exist is empty */
            missing[s] = true;
        }
        /* The lines, pointing into the text as read: edits on the main
         * thread leave that alone. */
        long n = compared_lines(*doc_[s]);
        line_[s] = (tv::Line*)malloc((size_t)(n > 0 ? n : 1) * sizeof(tv::Line));
        for (long i = 0; line_[s] && i < n; i++) {
            line_[s][i].s = doc_[s]->line(i);
            line_[s][i].n = doc_[s]->length(i);
        }
        lines_[s] = n;
    }
    post(STAGE_LOADED);
    if (cancelled_) {
        post(STAGE_DONE);
        return;
    }
    t0 = now();
    if (line_[0] && line_[1]) {
        tv::Diff d;
        d.set_algorithm(opt_.algorithm);
        d.compare_lines(line_[0], lines_[0], line_[1], lines_[1], opt_.flags);
        if (!cancelled_) {
            unsigned char* ign = 0;
            if (opt_.flags & tv::IGNORE_BLANK_LINES) {
                ign = (unsigned char*)malloc((size_t)(d.count() > 0 ? d.count() : 1));
                for (long i = 0; ign && i < d.count(); i++)
                    ign[i] = d.ignored(i) ? 1 : 0;
            }
            map.build(d.hunks(), d.count(), ign, line_[0], lines_[0], line_[1], lines_[1]);
            free(ign);
            exact = d.exact();
        }
    } else {
        cancelled_ = 1;     /* out of memory: no result */
    }
    seconds = now() - t0;
    post(STAGE_DONE);
}

} /* namespace ttrm */
