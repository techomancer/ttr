/*
 * src/ttrm/compare.h - a comparison of two texts, done by a worker
 * thread (ttrm/DESIGN.md section 4.5). Each side is either read from
 * its file by the thread, or copied from the document the window
 * edits, before the thread starts. The thread says when the files are
 * read, compares, builds the row map and says so again; it tells the
 * main thread through a pipe that Xt watches, and touches nothing of
 * Xt.
 *
 * A document the thread read is the window's once it is taken (at
 * STAGE_LOADED): the window may edit it at once, since the thread's
 * lines point into the text as read, which edits leave alone (te keeps
 * it until the document goes). If the window lets the document go while
 * the thread still runs, it hands it back with keep(), and it goes
 * with the job. The main thread frees a job when its STAGE_DONE comes.
 */
#ifndef TTRM_COMPARE_H
#define TTRM_COMPARE_H

#include "rowmap.h"
#include "../../te/document.h"

#include <time.h>

namespace ttrm {

struct Options {
    unsigned flags;     /* tv::IGNORE_* */
    int algorithm;      /* tv::MYERS, tv::HISTOGRAM */
};

enum Stage {
    STAGE_LOADED = 1,   /* the documents read can be taken */
    STAGE_DONE = 2      /* the hunks and the map are there, or the job was cancelled */
};

/* The lines of a document that are compared and shown: all but the
 * empty line te keeps after a final line end ("a\nb\n" is two lines). */
long compared_lines(const te::Document& d);

/* A file's state on disk, to notice changes by other programs. */
struct Stamp {
    bool exists;
    time_t mtime;
    long size;

    Stamp() : exists(false), mtime(0), size(0) {}
    bool operator==(const Stamp& o) const
    {
        return exists == o.exists && (!exists || (mtime == o.mtime && size == o.size));
    }
    bool operator!=(const Stamp& o) const { return !(*this == o); }
};
Stamp stamp_of(const char* path);

class Job {
public:
    explicit Job(const Options& o);
    ~Job();

    /* Before start(): a side is read from its file by the thread, or
     * is the text of d now (copied). False when memory ran out. */
    bool load(int side, const char* path);
    bool snapshot(int side, const te::Document& d);
    bool loads(int side) const { return path_[side] != 0; }

    /* Start the thread; it writes {this, stage} to fd at each stage.
     * False if no thread could be made (then run() it here). */
    bool start(int fd);
    void run();
    /* Ask it to stop at the next stage (the diff itself runs to its
     * end; its result is then dropped). */
    void cancel() { cancelled_ = 1; }
    bool cancelled() const { return cancelled_ != 0; }
    bool ended() const { return ended_; }
    void set_ended() { ended_ = true; }

    /* Once STAGE_LOADED, for the sides it read: */
    te::Document* take(int side);
    void keep(te::Document* d);
    int err[2];             /* errno of reading each side; 0 */
    Stamp stamp[2];
    bool missing[2];        /* the file does not exist (shown empty) */
    bool binary;            /* a side read is binary: see same, differ_at */
    bool same;              /* binary: the bytes are equal */
    long differ_at;         /* binary: the first byte that differs; -1 */
    /* Once STAGE_DONE (the main thread must not look before): */
    RowMap map;
    bool exact;
    double seconds;         /* the comparison's time */

private:
    char* path_[2];         /* sides to read */
    te::Document* doc_[2];  /* ... read into these */
    bool taken_[2];
    char* text_[2];         /* sides copied: their lines' bytes */
    tv::Line* line_[2];     /* the lines to compare, either way */
    long lines_[2];
    te::Document** kept_;
    int nkept_;
    Options opt_;
    int fd_;
    volatile int cancelled_;
    bool ended_;

    void post(int stage);
    void compare_binary();

    Job(const Job&);
    Job& operator=(const Job&);
};

/* What the pipe carries. */
struct Message {
    Job* job;
    int stage;
};

} /* namespace ttrm */

#endif
