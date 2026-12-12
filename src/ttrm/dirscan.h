/*
 * src/ttrm/dirscan.h - two directory trees compared (ttrm/DESIGN.md
 * section 6). The tree has one node per name found on either side;
 * worker threads read the directories and compare the files, and post
 * what they found; the main thread puts it into the tree. The tree is
 * the main thread's alone: the threads get copies of the paths they
 * work on, and their results wait in a list until drain() takes them.
 * Nothing here touches X.
 */
#ifndef TTRM_DIRSCAN_H
#define TTRM_DIRSCAN_H

#include "../core/str.h"
#include "../../tl/port.h"

#include <pthread.h>

namespace ttrm {

/* What "same" means (section 6.2). */
enum DirMethod {
    DM_QUICK,       /* size and modification time */
    DM_CONTENT,     /* the bytes */
    DM_TEXT         /* the lines, with the file view's filters */
};

struct DirOptions {
    int method;
    unsigned flags;         /* tv::IGNORE_*, for DM_TEXT */
    bool follow_links;      /* compare what links point to, not where */
    bool ignore_case;       /* sort names ignoring case */
    ttr::Str exclude;       /* shell patterns, separated by blanks */
    int threads;            /* 0: one per core, at most 8 (2 on IRIX) */

    DirOptions() : method(DM_CONTENT), flags(0), follow_links(false), ignore_case(false),
                   threads(0) {}
};

enum EntryKind {
    EK_NONE,        /* not on this side */
    EK_FILE,
    EK_DIR,
    EK_LINK,
    EK_OTHER        /* devices, FIFOs, sockets: listed, never read */
};

enum DirStatus {
    ST_PENDING,     /* not compared yet (a directory: something in it) */
    ST_SAME,
    ST_DIFFERS,
    ST_LEFT,        /* only on the left */
    ST_RIGHT,       /* only on the right */
    ST_ERROR,
    ST_COUNT
};

struct SideInfo {
    unsigned char kind;     /* EntryKind */
    int err;                /* errno of looking at it or reading it */
    uint64_t size;
    long mtime;
};

enum {
    NF_READ = 1,            /* a directory whose entries are in the tree */
    NF_OPEN = 2,            /* shown open (the view's) */
    NF_DEAD = 4,            /* replaced or gone: not shown, results dropped */
    NF_MISMATCH = 8,        /* a file on one side, a directory on the other */
    NF_OWN_PENDING = 16,    /* counts in pending itself */
    NF_OWN_DIFFER = 32      /* counts in differ itself */
};

struct Node {
    int name;               /* offset in the names */
    int parent;
    int first, count;       /* the entries of a directory, sorted */
    SideInfo side[2];
    unsigned char status;   /* a file's; a directory's is worked out */
    unsigned char flags;
    int pending, differ;    /* in it and under it, itself included */
};

class DirCompare {
public:
    DirCompare(const char* left, const char* right, const DirOptions& o);
    ~DirCompare();          /* stops the threads and waits for them */

    /* Start; a byte is written to fd when results wait. False if no
     * thread could be made. */
    bool start(int fd);
    /* Main thread, after a byte came: put the results into the tree.
     * True if anything changed; *structure: rows came or went. */
    bool drain(bool* structure);
    /* Work not done yet (directories to read, files to compare). */
    long outstanding() const { return outstanding_; }
    bool cancelled() const { return cancelled_; }
    /* Esc: the threads stop after what they are doing; rows not
     * compared stay "comparing...". */
    void cancel();
    /* Compare this file before the others (it is on screen). */
    void urge(int node);
    /* Look at a node again (after a copy or a delete). */
    void refresh(int node);
    /* For tests: drain until all is done. */
    void wait(int fd);

    /* The tree; node 0 is the root (both directories). */
    int nodes() const { return nnodes_; }
    const Node& node(int i) const { return nodes_[i]; }
    const char* name(int i) const { return names_ + nodes_[i].name; }
    int status(int i) const;
    bool is_dir(int i) const
    {
        return nodes_[i].side[0].kind == EK_DIR || nodes_[i].side[1].kind == EK_DIR;
    }
    void set_open(int i, bool on);
    /* The path under the roots ("" for the root), and on a side. */
    ttr::Str rel(int i) const;
    /* The node at a path under the roots ("a/b"); -1 if none. */
    int find(const char* rel) const;
    ttr::Str path(int side, int i) const;
    const char* root(int side) const { return root_[side].c_str(); }
    /* Files (not directories) by status, and directories read. */
    long count(int status) const { return counts_[status]; }
    long dirs_read() const { return dirs_read_; }
    double seconds() const { return seconds_; }
    const DirOptions& options() const { return opt_; }
    int threads() const { return nthreads_; }

    /* Public for the thread function. */
    void work();

    struct Task;
    struct Result;

private:
    struct Queue {
        Task** v;
        long head, n, cap;
        Queue() : v(0), head(0), n(0), cap(0) {}
    };

    int add_node(const char* name, int parent);
    int add_name(const char* s);
    void own(int i, bool pending, bool differ);
    void add_up(int i, int dp, int dd);
    void set_leaf_status(int i, int st);
    void kill_below(int i);
    void classify(int i);
    void queue_scan(int i);
    void queue_compare(int i);
    void push(Queue* q, Task* t);
    Task* pop(Queue* q);
    Task* take();
    void release(Task* t);
    Task* new_task(int kind, int node);
    void apply(Result* r);
    void apply_scan(Result* r);
    void apply_compare(Result* r);
    Result* do_scan(Task* t, char* buf);
    Result* do_compare(Task* t, char* buf);

    ttr::Str root_[2];
    DirOptions opt_;
    char** patterns_;
    int npatterns_;

    Node* nodes_;
    int nnodes_, cap_nodes_;
    char* names_;
    int nnames_, cap_names_;
    Task** task_;           /* per node: its task, until the result is in */
    long counts_[ST_COUNT];
    long dirs_read_;
    long outstanding_;
    double t0_, seconds_;
    bool cancelled_;

    /* Shared with the threads, under mu_. */
    pthread_mutex_t mu_;
    pthread_cond_t cv_;
    Queue scans_, urgent_, compares_;
    Result* results_;       /* newest first */
    Task* tasks_;           /* every task not freed */
    bool woke_;
    volatile int stop_;
    int fd_;
    pthread_t* thr_;
    int nthreads_;
    bool started_;

    DirCompare(const DirCompare&);
    DirCompare& operator=(const DirCompare&);
};

} /* namespace ttrm */

#endif
