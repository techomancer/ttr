#include "dirscan.h"

#include "../../tv/diff.h"

#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <fnmatch.h>
#include <poll.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <sys/time.h>
#include <unistd.h>

namespace ttrm {

namespace {

enum { T_SCAN, T_COMPARE };

/* Files are compared in blocks of this size. */
const size_t k_block = 1024 * 1024;
/* A NUL in this many first bytes makes a file binary (section 4.2). */
const size_t k_sniff = 8192;
/* Text compares read whole files up to this; bigger ones compare bytes. */
#if defined(__sgi)
const uint64_t k_text_max = 64 * 1024 * 1024;
#else
const uint64_t k_text_max = 1024 * 1024 * 1024;
#endif
const int k_path = 4096;

double now_s()
{
    struct timeval tv;
    gettimeofday(&tv, 0);
    return tv.tv_sec + tv.tv_usec / 1e6;
}

/* "a" + "/" + "b", or just "a" when b is empty. False if too long. */
bool join(char* out, const char* a, const char* b)
{
    size_t na = strlen(a), nb = strlen(b);
    if (na + nb + 2 > (size_t)k_path)
        return false;
    memcpy(out, a, na);
    if (nb) {
        if (na == 0 || out[na - 1] != '/')
            out[na++] = '/';
        memcpy(out + na, b, nb);
    }
    out[na + nb] = 0;
    return true;
}

int kind_of(unsigned mode)
{
    return S_ISREG(mode) ? EK_FILE : S_ISDIR(mode) ? EK_DIR : S_ISLNK(mode) ? EK_LINK : EK_OTHER;
}

/* One entry of a directory as read, on one side. */
struct Item {
    const char* name;
    size_t off;             /* of name in the list's names, while reading */
    SideInfo info;
    unsigned mode;
    unsigned long rdev;
};

struct ItemList {
    Item* v;
    int n, cap;
    char* names;
    size_t nnames, cap_names;
    ItemList() : v(0), n(0), cap(0), names(0), nnames(0), cap_names(0) {}
    ~ItemList()
    {
        free(v);
        free(names);
    }
};

void look(const char* path, bool follow, SideInfo* out, unsigned* mode, unsigned long* rdev)
{
    struct stat st;
    int r = follow ? stat(path, &st) : lstat(path, &st);
    if (r != 0 && follow)
        r = lstat(path, &st);   /* a link to nothing is shown as the link */
    out->err = 0;
    out->size = 0;
    out->mtime = 0;
    *mode = 0;
    *rdev = 0;
    if (r != 0) {
        out->kind = errno == ENOENT ? EK_NONE : EK_OTHER;
        out->err = errno == ENOENT ? 0 : errno;
        return;
    }
    out->kind = (unsigned char)kind_of(st.st_mode);
    out->size = (uint64_t)st.st_size;
    out->mtime = (long)st.st_mtime;
    *mode = st.st_mode;
    *rdev = (unsigned long)st.st_rdev;
}

bool excluded(char** pat, int n, const char* name)
{
    for (int i = 0; i < n; i++)
        if (fnmatch(pat[i], name, 0) == 0)
            return true;
    return false;
}

/* Read a directory's entries; 0 or an errno value. Names point into
 * list->names, fixed up once all are read. */
int read_dir(const char* dir, bool follow, char** pat, int npat, ItemList* list,
             volatile int* stop)
{
    DIR* d = opendir(dir);
    if (!d)
        return errno;
    char path[k_path];
    struct dirent* e;
    while ((e = readdir(d)) != 0 && !*stop) {
        const char* nm = e->d_name;
        if (nm[0] == '.' && (nm[1] == 0 || (nm[1] == '.' && nm[2] == 0)))
            continue;
        if (excluded(pat, npat, nm))
            continue;
        if (list->n == list->cap) {
            int cap = list->cap ? list->cap * 2 : 64;
            Item* v = (Item*)realloc(list->v, (size_t)cap * sizeof(Item));
            if (!v) {
                closedir(d);
                return ENOMEM;
            }
            list->v = v;
            list->cap = cap;
        }
        size_t len = strlen(nm) + 1;
        if (list->nnames + len > list->cap_names) {
            size_t cap = list->cap_names ? list->cap_names * 2 : 4096;
            while (cap < list->nnames + len)
                cap *= 2;
            char* p = (char*)realloc(list->names, cap);
            if (!p) {
                closedir(d);
                return ENOMEM;
            }
            list->names = p;
            list->cap_names = cap;
        }
        memcpy(list->names + list->nnames, nm, len);
        Item& it = list->v[list->n++];
        it.name = 0;
        it.off = list->nnames;
        list->nnames += len;
        if (!join(path, dir, nm)) {
            it.info.kind = EK_OTHER;
            it.info.err = ENAMETOOLONG;
            it.info.size = 0;
            it.info.mtime = 0;
            it.mode = 0;
            it.rdev = 0;
        } else {
            look(path, follow, &it.info, &it.mode, &it.rdev);
            if (it.info.kind == EK_NONE) {
                /* Gone between readdir and lstat. */
                list->n--;
                continue;
            }
        }
    }
    closedir(d);
    for (int i = 0; i < list->n; i++)
        list->v[i].name = list->names + list->v[i].off;
    return 0;
}

bool g_ignore_case;     /* for the sort's comparison; set under the sort lock */
pthread_mutex_t g_sort_mu = PTHREAD_MUTEX_INITIALIZER;

int name_cmp(const char* a, const char* b, bool ic)
{
    if (ic) {
        int c = strcasecmp(a, b);
        if (c)
            return c;
    }
    return strcmp(a, b);
}

int item_cmp(const void* a, const void* b)
{
    return name_cmp(((const Item*)a)->name, ((const Item*)b)->name, g_ignore_case);
}

void sort_items(ItemList* l, bool ic)
{
    if (l->n < 2)
        return;
    /* qsort has no context argument; the flag is shared, so sorts take
     * turns (they are short next to reading the directories). */
    pthread_mutex_lock(&g_sort_mu);
    g_ignore_case = ic;
    qsort(l->v, (size_t)l->n, sizeof(Item), item_cmp);
    pthread_mutex_unlock(&g_sort_mu);
}

/* Two files' bytes: SAME, DIFFERS or ERROR (*err). */
int compare_bytes(const char* a, const char* b, char* buf, volatile int* stop, int* err)
{
    int fa = open(a, O_RDONLY);
    if (fa < 0) {
        *err = errno;
        return ST_ERROR;
    }
    int fb = open(b, O_RDONLY);
    if (fb < 0) {
        *err = errno;
        close(fa);
        return ST_ERROR;
    }
    int st = ST_SAME;
    char* ba = buf;
    char* bb = buf + k_block;
    for (;;) {
        if (*stop) {
            st = ST_PENDING;
            break;
        }
        ssize_t na = 0, nb = 0;
        /* Fill both blocks (reads may come short). */
        while ((size_t)na < k_block) {
            ssize_t k = read(fa, ba + na, k_block - (size_t)na);
            if (k < 0 && errno == EINTR)
                continue;
            if (k < 0) {
                *err = errno;
                st = ST_ERROR;
                break;
            }
            if (k == 0)
                break;
            na += k;
        }
        while (st != ST_ERROR && (size_t)nb < k_block) {
            ssize_t k = read(fb, bb + nb, k_block - (size_t)nb);
            if (k < 0 && errno == EINTR)
                continue;
            if (k < 0) {
                *err = errno;
                st = ST_ERROR;
                break;
            }
            if (k == 0)
                break;
            nb += k;
        }
        if (st == ST_ERROR)
            break;
        if (na != nb || memcmp(ba, bb, (size_t)na) != 0) {
            st = ST_DIFFERS;
            break;
        }
        if (na == 0)
            break;
    }
    close(fa);
    close(fb);
    return st;
}

/* A whole file into memory; 0 or an errno value. */
int read_all(const char* path, char** out, size_t* n)
{
    *out = 0;
    *n = 0;
    int fd = open(path, O_RDONLY);
    if (fd < 0)
        return errno;
    struct stat st;
    if (fstat(fd, &st) != 0) {
        int e = errno;
        close(fd);
        return e;
    }
    size_t cap = (size_t)st.st_size + 1;
    char* p = (char*)malloc(cap);
    if (!p) {
        close(fd);
        return ENOMEM;
    }
    size_t got = 0;
    for (;;) {
        if (got + 1 >= cap) {
            /* It grew while being read. */
            char* q = (char*)realloc(p, cap * 2);
            if (!q) {
                free(p);
                close(fd);
                return ENOMEM;
            }
            p = q;
            cap *= 2;
        }
        ssize_t k = read(fd, p + got, cap - 1 - got);
        if (k < 0 && errno == EINTR)
            continue;
        if (k < 0) {
            int e = errno;
            free(p);
            close(fd);
            return e;
        }
        if (k == 0)
            break;
        got += (size_t)k;
    }
    close(fd);
    *out = p;
    *n = got;
    return 0;
}

bool binary(const char* s, size_t n)
{
    return memchr(s, 0, n < k_sniff ? n : k_sniff) != 0;
}

/* A text's lines as ids: the empty piece after a final line end is not
 * a line, and blank lines are left out when they are ignored. */
long* line_ids(tv::Interner& in, const char* s, size_t n, unsigned flags, long* count)
{
    long lines = 0;
    for (size_t i = 0; i < n; i++)
        if (s[i] == '\n')
            lines++;
    long* ids = (long*)malloc((size_t)(lines + 1) * sizeof(long));
    if (!ids)
        return 0;
    long k = 0;
    size_t start = 0;
    while (start < n) {
        const char* nl = (const char*)memchr(s + start, '\n', n - start);
        size_t end = nl ? (size_t)(nl - s) : n;
        const char* line = s + start;
        size_t len = end - start;
        if (!(flags & tv::IGNORE_BLANK_LINES) || !tv::Interner::blank(line, len))
            ids[k++] = in.id(line, len);
        start = end + 1;
    }
    *count = k;
    return ids;
}

/* Two files as text, with the filters of the file view. */
int compare_text(const char* a, const char* b, uint64_t sa, uint64_t sb, unsigned flags,
                 char* buf, volatile int* stop, int* err)
{
    if (sa == sb) {
        int st = compare_bytes(a, b, buf, stop, err);
        if (st != ST_DIFFERS)
            return st;
    }
    if (sa > k_text_max || sb > k_text_max)
        return sa == sb ? ST_DIFFERS : ST_DIFFERS;
    char *ta, *tb;
    size_t na, nb;
    *err = read_all(a, &ta, &na);
    if (*err)
        return ST_ERROR;
    *err = read_all(b, &tb, &nb);
    if (*err) {
        free(ta);
        return ST_ERROR;
    }
    int st = ST_DIFFERS;
    if (!binary(ta, na) && !binary(tb, nb) && !*stop) {
        /* Only white space and case filters matter here. */
        tv::Interner in(flags & ~(unsigned)tv::IGNORE_BLANK_LINES);
        long la = 0, lb = 0;
        long* ia = line_ids(in, ta, na, flags, &la);
        long* ib = ia ? line_ids(in, tb, nb, flags, &lb) : 0;
        if (!ia || !ib) {
            *err = ENOMEM;
            st = ST_ERROR;
        } else if (la == lb && memcmp(ia, ib, (size_t)la * sizeof(long)) == 0) {
            st = ST_SAME;
        }
        free(ia);
        free(ib);
    }
    free(ta);
    free(tb);
    return *stop ? ST_PENDING : st;
}

/* A pair of entries (or one) as a file's status; ST_PENDING when its
 * contents must be compared, or for directories. */
int first_status(const SideInfo& l, const SideInfo& r, unsigned lmode, unsigned rmode,
                 unsigned long lrdev, unsigned long rrdev, const char* lpath, const char* rpath,
                 int method)
{
    if (l.err || r.err)
        return ST_ERROR;
    if (l.kind == EK_NONE)
        return r.kind == EK_NONE ? ST_SAME : ST_RIGHT;
    if (r.kind == EK_NONE)
        return ST_LEFT;
    if (l.kind != r.kind)
        return ST_DIFFERS;
    switch (l.kind) {
    case EK_DIR:
        return ST_PENDING;
    case EK_FILE:
        if (method == DM_QUICK)
            return l.size == r.size && l.mtime == r.mtime ? ST_SAME : ST_DIFFERS;
        if (l.size == 0 && r.size == 0)
            return ST_SAME;
        if (method == DM_CONTENT && l.size != r.size)
            return ST_DIFFERS;
        return ST_PENDING;
    case EK_LINK: {
        char ta[k_path], tb[k_path];
        ssize_t na = readlink(lpath, ta, sizeof(ta) - 1);
        ssize_t nb = readlink(rpath, tb, sizeof(tb) - 1);
        if (na < 0 || nb < 0)
            return ST_ERROR;
        return na == nb && memcmp(ta, tb, (size_t)na) == 0 ? ST_SAME : ST_DIFFERS;
    }
    default:
        if ((lmode & S_IFMT) != (rmode & S_IFMT))
            return ST_DIFFERS;
        if ((S_ISCHR(lmode) || S_ISBLK(lmode)) && lrdev != rrdev)
            return ST_DIFFERS;
        return ST_SAME;
    }
}

int default_threads()
{
    long n = 1;
#if defined(_SC_NPROCESSORS_ONLN)
    n = sysconf(_SC_NPROCESSORS_ONLN);
#elif defined(_SC_NPROC_ONLN)
    n = sysconf(_SC_NPROC_ONLN);
#endif
#if defined(__sgi)
    const long most = 2;
#else
    const long most = 8;
#endif
    if (n < 2)
        n = 2;      /* one reads directories while another compares */
    return (int)(n > most ? most : n);
}

} /* namespace */

/* Work for a thread. A task can sit in two queues (urge() puts it at
 * the front too); refs counts them, and it is freed when no queue holds
 * it and its result is in the tree. */
struct DirCompare::Task {
    int kind;
    int node;
    int refs;
    bool taken, applied, urged, dropped;
    volatile int stop;      /* cancelled: cut it short, drop its result */
    unsigned char sides;    /* T_SCAN: the sides that are directories */
    uint64_t size[2];
    Task* prev;
    Task* next;
    char rel[1];            /* the path under the roots */
};

struct DirCompare::Result {
    Result* next;
    Task* task;
    int err[2];
    /* T_SCAN: the entries, sorted; names in one block. */
    struct Entry {
        int name;
        SideInfo side[2];
        unsigned char status;
    };
    Entry* e;
    int n;
    char* names;
    /* T_COMPARE */
    int status;
};

extern "C" {
static void* ttrm_dir_thread(void* p)
{
    ((DirCompare*)p)->work();
    return 0;
}
}

DirCompare::DirCompare(const char* left, const char* right, const DirOptions& o)
    : opt_(o), patterns_(0), npatterns_(0), nodes_(0), nnodes_(0), cap_nodes_(0), names_(0),
      nnames_(0), cap_names_(0), task_(0), dirs_read_(0), outstanding_(0), t0_(now_s()),
      seconds_(0), cancelled_(false), results_(0), tasks_(0), woke_(false), stop_(0), fd_(-1), thr_(0),
      nthreads_(0), started_(false)
{
    root_[0] = left;
    root_[1] = right;
    for (int i = 0; i < ST_COUNT; i++)
        counts_[i] = 0;
    pthread_mutex_init(&mu_, 0);
    pthread_cond_init(&cv_, 0);
    /* The exclude patterns, split at blanks. */
    const char* p = opt_.exclude.c_str();
    while (*p) {
        while (*p == ' ' || *p == '\t' || *p == ';')
            p++;
        const char* s = p;
        while (*p && *p != ' ' && *p != '\t' && *p != ';')
            p++;
        if (p == s)
            continue;
        char** v = (char**)realloc(patterns_, (size_t)(npatterns_ + 1) * sizeof(char*));
        if (!v)
            break;
        patterns_ = v;
        char* pat = (char*)malloc((size_t)(p - s) + 1);
        if (!pat)
            break;
        memcpy(pat, s, (size_t)(p - s));
        pat[p - s] = 0;
        patterns_[npatterns_++] = pat;
    }
    int root = add_node("", -1);
    if (root == 0) {
        unsigned m;
        unsigned long rd;
        for (int s = 0; s < 2; s++)
            look(root_[s].c_str(), true, &nodes_[0].side[s], &m, &rd);
        classify(0);
    }
}

DirCompare::~DirCompare()
{
    pthread_mutex_lock(&mu_);
    for (Task* t = tasks_; t; t = t->next)
        t->stop = 1;
    stop_ = 1;
    pthread_cond_broadcast(&cv_);
    pthread_mutex_unlock(&mu_);
    for (int i = 0; i < nthreads_; i++)
        pthread_join(thr_[i], 0);
    free(thr_);
    while (results_) {
        Result* r = results_;
        results_ = r->next;
        free(r->e);
        free(r->names);
        free(r);
    }
    while (tasks_) {
        Task* t = tasks_;
        tasks_ = t->next;
        free(t);
    }
    free(scans_.v);
    free(urgent_.v);
    free(compares_.v);
    for (int i = 0; i < npatterns_; i++)
        free(patterns_[i]);
    free(patterns_);
    free(nodes_);
    free(names_);
    free(task_);
    pthread_cond_destroy(&cv_);
    pthread_mutex_destroy(&mu_);
}

bool DirCompare::start(int fd)
{
    fd_ = fd;
    int n = opt_.threads > 0 ? opt_.threads : default_threads();
    thr_ = (pthread_t*)malloc((size_t)n * sizeof(pthread_t));
    if (!thr_)
        return false;
    pthread_attr_t a;
    pthread_attr_init(&a);
    pthread_attr_setstacksize(&a, 256 * 1024);
    for (int i = 0; i < n; i++) {
        if (pthread_create(&thr_[nthreads_], &a, ttrm_dir_thread, this) != 0)
            break;
        nthreads_++;
    }
    pthread_attr_destroy(&a);
    started_ = true;
    if (nthreads_ == 0) {
        stop_ = 1;
        return false;
    }
    return true;
}

/* Queued work is dropped, work under way is cut short; the threads
 * stay for refresh(). */
void DirCompare::cancel()
{
    cancelled_ = true;
    pthread_mutex_lock(&mu_);
    for (Task* t = tasks_; t; t = t->next)
        t->stop = 1;
    Queue* qs[3] = { &scans_, &urgent_, &compares_ };
    for (int q = 0; q < 3; q++) {
        Task* t;
        while ((t = pop(qs[q])) != 0) {
            t->refs--;
            if (!t->taken) {
                t->taken = true;
                t->dropped = true;
            }
        }
    }
    /* The dropped ones' results never come: done with them here. */
    Task* t = tasks_;
    while (t) {
        Task* next = t->next;
        if (t->dropped && !t->applied) {
            outstanding_--;
            if (task_[t->node] == t)
                task_[t->node] = 0;
            t->applied = true;
            release(t);
        }
        t = next;
    }
    pthread_mutex_unlock(&mu_);
}

/* ---- the tree (main thread) ---- */

int DirCompare::add_name(const char* s)
{
    int len = (int)strlen(s) + 1;
    if (nnames_ + len > cap_names_) {
        int cap = cap_names_ ? cap_names_ : 65536;
        while (cap < nnames_ + len)
            cap *= 2;
        char* p = (char*)realloc(names_, (size_t)cap);
        if (!p)
            return -1;
        names_ = p;
        cap_names_ = cap;
    }
    memcpy(names_ + nnames_, s, (size_t)len);
    int at = nnames_;
    nnames_ += len;
    return at;
}

int DirCompare::add_node(const char* name, int parent)
{
    if (nnodes_ == cap_nodes_) {
        int cap = cap_nodes_ ? cap_nodes_ * 2 : 1024;
        Node* v = (Node*)realloc(nodes_, (size_t)cap * sizeof(Node));
        if (!v)
            return -1;
        nodes_ = v;
        Task** t = (Task**)realloc(task_, (size_t)cap * sizeof(Task*));
        if (!t)
            return -1;
        task_ = t;
        cap_nodes_ = cap;
    }
    int nm = add_name(name);
    if (nm < 0)
        return -1;
    Node& n = nodes_[nnodes_];
    memset(&n, 0, sizeof(n));
    n.name = nm;
    n.parent = parent;
    n.first = -1;
    n.status = ST_PENDING;
    task_[nnodes_] = 0;
    return nnodes_++;
}

int DirCompare::status(int i) const
{
    const Node& n = nodes_[i];
    if (!(n.side[0].kind == EK_DIR || n.side[1].kind == EK_DIR))
        return n.status;
    if (n.side[0].err || n.side[1].err)
        return ST_ERROR;
    if (n.side[0].kind == EK_NONE)
        return ST_RIGHT;
    if (n.side[1].kind == EK_NONE)
        return ST_LEFT;
    if (n.flags & NF_MISMATCH)
        return ST_DIFFERS;
    if (n.differ > 0)
        return ST_DIFFERS;
    if (n.pending > 0)
        return ST_PENDING;
    return ST_SAME;
}

void DirCompare::set_open(int i, bool on)
{
    if (on)
        nodes_[i].flags |= NF_OPEN;
    else
        nodes_[i].flags &= (unsigned char)~NF_OPEN;
}

/* Add to the counts of i and every directory above it. */
void DirCompare::add_up(int i, int dp, int dd)
{
    if (!dp && !dd)
        return;
    for (; i >= 0; i = nodes_[i].parent) {
        nodes_[i].pending += dp;
        nodes_[i].differ += dd;
    }
}

/* What node i counts as itself. */
void DirCompare::own(int i, bool pending, bool differ)
{
    Node& n = nodes_[i];
    int dp = (pending ? 1 : 0) - (n.flags & NF_OWN_PENDING ? 1 : 0);
    int dd = (differ ? 1 : 0) - (n.flags & NF_OWN_DIFFER ? 1 : 0);
    n.flags &= (unsigned char)~(NF_OWN_PENDING | NF_OWN_DIFFER);
    if (pending)
        n.flags |= NF_OWN_PENDING;
    if (differ)
        n.flags |= NF_OWN_DIFFER;
    add_up(i, dp, dd);
}

void DirCompare::set_leaf_status(int i, int st)
{
    Node& n = nodes_[i];
    counts_[n.status]--;
    n.status = (unsigned char)st;
    counts_[st]++;
    own(i, st == ST_PENDING, st != ST_PENDING && st != ST_SAME);
}

/* A node that was just looked at: its status, and what is queued for
 * it. Its counts are its own; the caller added it to its parent's. */
void DirCompare::classify(int i)
{
    Node& n = nodes_[i];
    const SideInfo& l = n.side[0];
    const SideInfo& r = n.side[1];
    if (l.kind == EK_DIR || r.kind == EK_DIR) {
        if ((l.kind != EK_DIR && l.kind != EK_NONE) || (r.kind != EK_DIR && r.kind != EK_NONE))
            n.flags |= NF_MISMATCH;
        bool err = l.err || r.err;
        bool one = l.kind == EK_NONE || r.kind == EK_NONE;
        own(i, !err, err || one || (n.flags & NF_MISMATCH));
        if (!err)
            queue_scan(i);
        else
            n.flags |= NF_READ;
        return;
    }
    counts_[n.status]++;
    set_leaf_status(i, n.status);
    if (n.status == ST_PENDING)
        queue_compare(i);
}

/* Node i and all under it are replaced: no longer counted or shown. */
void DirCompare::kill_below(int i)
{
    Node& n = nodes_[i];
    if (n.first < 0)
        return;
    for (int c = n.first; c < n.first + n.count; c++) {
        Node& k = nodes_[c];
        if (k.flags & NF_DEAD)
            continue;
        k.flags |= NF_DEAD;
        if (!(k.side[0].kind == EK_DIR || k.side[1].kind == EK_DIR))
            counts_[k.status]--;
        kill_below(c);
    }
}

ttr::Str DirCompare::rel(int i) const
{
    /* From the leaf up, then turned around. */
    int chain[512];
    int n = 0;
    for (int k = i; k > 0 && n < 512; k = nodes_[k].parent)
        chain[n++] = k;
    char buf[k_path];
    size_t len = 0;
    buf[0] = 0;
    for (int j = n - 1; j >= 0; j--) {
        const char* nm = name(chain[j]);
        size_t l = strlen(nm);
        if (len + l + 2 > sizeof(buf))
            break;
        if (len)
            buf[len++] = '/';
        memcpy(buf + len, nm, l);
        len += l;
        buf[len] = 0;
    }
    return ttr::Str(buf);
}

int DirCompare::find(const char* rel) const
{
    int i = 0;
    const char* p = rel;
    while (*p) {
        const char* e = strchr(p, '/');
        size_t n = e ? (size_t)(e - p) : strlen(p);
        const Node& nd = nodes_[i];
        int hit = -1;
        for (int c = nd.first; nd.first >= 0 && c < nd.first + nd.count && hit < 0; c++)
            if (!(nodes_[c].flags & NF_DEAD) && strncmp(name(c), p, n) == 0 && name(c)[n] == 0)
                hit = c;
        if (hit < 0)
            return -1;
        i = hit;
        p = e ? e + 1 : p + n;
    }
    return i;
}

ttr::Str DirCompare::path(int side, int i) const
{
    char buf[k_path];
    if (!join(buf, root_[side].c_str(), rel(i).c_str()))
        return ttr::Str("");
    return ttr::Str(buf);
}

/* ---- queues (main thread pushes, threads pop; under mu_) ---- */

DirCompare::Task* DirCompare::new_task(int kind, int node)
{
    ttr::Str r = rel(node);
    size_t len = strlen(r.c_str());
    Task* t = (Task*)malloc(sizeof(Task) + len);
    if (!t)
        return 0;
    t->kind = kind;
    t->node = node;
    t->refs = 0;
    t->taken = t->applied = t->urged = t->dropped = false;
    t->stop = 0;
    t->sides = 0;
    t->size[0] = nodes_[node].side[0].size;
    t->size[1] = nodes_[node].side[1].size;
    memcpy(t->rel, r.c_str(), len + 1);
    return t;
}

void DirCompare::push(Queue* q, Task* t)
{
    if (q->head + q->n == q->cap) {
        if (q->head > 0) {
            memmove(q->v, q->v + q->head, (size_t)q->n * sizeof(Task*));
            q->head = 0;
        }
        if (q->n == q->cap) {
            long cap = q->cap ? q->cap * 2 : 256;
            Task** v = (Task**)realloc(q->v, (size_t)cap * sizeof(Task*));
            if (!v)
                return;
            q->v = v;
            q->cap = cap;
        }
    }
    q->v[q->head + q->n++] = t;
    t->refs++;
}

DirCompare::Task* DirCompare::pop(Queue* q)
{
    if (!q->n)
        return 0;
    Task* t = q->v[q->head++];
    q->n--;
    if (!q->n)
        q->head = 0;
    return t;
}

void DirCompare::release(Task* t)
{
    if (t->refs > 0 || !t->applied)
        return;
    if (t->prev)
        t->prev->next = t->next;
    else
        tasks_ = t->next;
    if (t->next)
        t->next->prev = t->prev;
    free(t);
}

/* The next task: directories first (the tree fills quickly), then the
 * files on screen, newest first, then the rest in order. */
DirCompare::Task* DirCompare::take()
{
    for (;;) {
        Task* t = pop(&scans_);
        if (!t && urgent_.n) {
            t = urgent_.v[urgent_.head + urgent_.n - 1];
            urgent_.n--;
            if (!urgent_.n)
                urgent_.head = 0;
        }
        if (!t)
            t = pop(&compares_);
        if (!t)
            return 0;
        t->refs--;
        if (t->taken) {
            release(t);
            continue;
        }
        t->taken = true;
        return t;
    }
}

void DirCompare::queue_scan(int i)
{
    Task* t = new_task(T_SCAN, i);
    if (!t)
        return;
    for (int s = 0; s < 2; s++)
        if (nodes_[i].side[s].kind == EK_DIR)
            t->sides |= (unsigned char)(1 << s);
    task_[i] = t;
    outstanding_++;
    pthread_mutex_lock(&mu_);
    t->prev = 0;
    t->next = tasks_;
    if (tasks_)
        tasks_->prev = t;
    tasks_ = t;
    push(&scans_, t);
    pthread_cond_signal(&cv_);
    pthread_mutex_unlock(&mu_);
}

void DirCompare::queue_compare(int i)
{
    Task* t = new_task(T_COMPARE, i);
    if (!t)
        return;
    task_[i] = t;
    outstanding_++;
    pthread_mutex_lock(&mu_);
    t->prev = 0;
    t->next = tasks_;
    if (tasks_)
        tasks_->prev = t;
    tasks_ = t;
    push(&compares_, t);
    pthread_cond_signal(&cv_);
    pthread_mutex_unlock(&mu_);
}

void DirCompare::urge(int node)
{
    if (node < 0 || node >= nnodes_ || !task_[node])
        return;
    pthread_mutex_lock(&mu_);
    Task* t = task_[node];
    if (!t->taken && !t->urged && t->kind == T_COMPARE) {
        t->urged = true;
        push(&urgent_, t);
    }
    pthread_mutex_unlock(&mu_);
}

/* ---- the threads ---- */

void DirCompare::work()
{
    char* buf = (char*)malloc(2 * k_block);
    pthread_mutex_lock(&mu_);
    while (!stop_) {
        Task* t = take();
        if (!t) {
            pthread_cond_wait(&cv_, &mu_);
            continue;
        }
        pthread_mutex_unlock(&mu_);
        Result* r = 0;
        if (buf)
            r = t->kind == T_SCAN ? do_scan(t, buf) : do_compare(t, buf);
        if (!r)
            r = (Result*)calloc(1, sizeof(Result));
        pthread_mutex_lock(&mu_);
        if (!r) {
            /* No memory even for that: the task stays undone. */
            continue;
        }
        r->task = t;
        r->next = results_;
        results_ = r;
        if (!woke_ && fd_ >= 0) {
            woke_ = true;
            char c = 1;
            ssize_t k = write(fd_, &c, 1);
            (void)k;
        }
    }
    pthread_mutex_unlock(&mu_);
    free(buf);
}

DirCompare::Result* DirCompare::do_scan(Task* t, char* buf)
{
    (void)buf;
    Result* r = (Result*)calloc(1, sizeof(Result));
    if (!r)
        return 0;
    ItemList list[2];
    char dir[2][k_path];
    for (int s = 0; s < 2; s++) {
        if (!join(dir[s], root_[s].c_str(), t->rel)) {
            r->err[s] = ENAMETOOLONG;
            continue;
        }
        if (!(t->sides & (1 << s)))
            continue;
        r->err[s] = read_dir(dir[s], opt_.follow_links, patterns_, npatterns_, &list[s], &t->stop);
        if (!r->err[s])
            sort_items(&list[s], opt_.ignore_case);
    }
    if (r->err[0] || r->err[1] || t->stop)
        return r;
    /* Merge the two sorted lists. */
    int cap = list[0].n + list[1].n;
    r->e = (Result::Entry*)malloc((size_t)(cap ? cap : 1) * sizeof(Result::Entry));
    r->names = (char*)malloc(list[0].nnames + list[1].nnames + 1);
    if (!r->e || !r->names) {
        r->err[0] = ENOMEM;
        return r;
    }
    size_t nn = 0;
    int i = 0, j = 0;
    char pa[k_path], pb[k_path];
    Result::Entry* tmp = r->e;
    int n = 0;
    while (i < list[0].n || j < list[1].n) {
        int c;
        if (i >= list[0].n)
            c = 1;
        else if (j >= list[1].n)
            c = -1;
        else
            c = name_cmp(list[0].v[i].name, list[1].v[j].name, opt_.ignore_case);
        Item none;
        memset(&none, 0, sizeof(none));
        const Item& a = c <= 0 ? list[0].v[i] : none;
        const Item& b = c >= 0 ? list[1].v[j] : none;
        const char* nm = c <= 0 ? a.name : b.name;
        Result::Entry& e = tmp[n++];
        size_t len = strlen(nm) + 1;
        memcpy(r->names + nn, nm, len);
        e.name = (int)nn;
        nn += len;
        e.side[0] = a.info;
        e.side[1] = b.info;
        if (c > 0)
            e.side[0].kind = EK_NONE;
        if (c < 0)
            e.side[1].kind = EK_NONE;
        join(pa, dir[0], nm);
        join(pb, dir[1], nm);
        e.status = (unsigned char)first_status(e.side[0], e.side[1], a.mode, b.mode, a.rdev,
                                               b.rdev, pa, pb, opt_.method);
        if (c <= 0)
            i++;
        if (c >= 0)
            j++;
    }
    /* Directories first, each part in name order. */
    Result::Entry* sorted = (Result::Entry*)malloc((size_t)(n ? n : 1) * sizeof(Result::Entry));
    if (sorted) {
        int k = 0;
        for (int pass = 0; pass < 2; pass++)
            for (int x = 0; x < n; x++) {
                bool d = tmp[x].side[0].kind == EK_DIR || tmp[x].side[1].kind == EK_DIR;
                if (d == (pass == 0))
                    sorted[k++] = tmp[x];
            }
        free(r->e);
        r->e = sorted;
    }
    r->n = n;
    return r;
}

DirCompare::Result* DirCompare::do_compare(Task* t, char* buf)
{
    Result* r = (Result*)calloc(1, sizeof(Result));
    if (!r)
        return 0;
    char a[k_path], b[k_path];
    if (!join(a, root_[0].c_str(), t->rel) || !join(b, root_[1].c_str(), t->rel)) {
        r->err[0] = ENAMETOOLONG;
        r->status = ST_ERROR;
        return r;
    }
    int err = 0;
    if (opt_.method == DM_TEXT)
        r->status = compare_text(a, b, t->size[0], t->size[1], opt_.flags, buf, &t->stop, &err);
    else
        r->status = compare_bytes(a, b, buf, &t->stop, &err);
    r->err[0] = err;
    return r;
}

/* ---- results (main thread) ---- */

bool DirCompare::drain(bool* structure)
{
    *structure = false;
    pthread_mutex_lock(&mu_);
    Result* list = results_;
    results_ = 0;
    woke_ = false;
    pthread_mutex_unlock(&mu_);
    /* Oldest first. */
    Result* rev = 0;
    while (list) {
        Result* n = list->next;
        list->next = rev;
        rev = list;
        list = n;
    }
    bool any = rev != 0;
    while (rev) {
        Result* r = rev;
        rev = r->next;
        if (r->task && r->task->kind == T_SCAN)
            *structure = true;
        apply(r);
        free(r->e);
        free(r->names);
        free(r);
    }
    if (any && outstanding_ == 0 && seconds_ == 0)
        seconds_ = now_s() - t0_;
    return any;
}

void DirCompare::apply(Result* r)
{
    Task* t = r->task;
    if (!t)
        return;
    outstanding_--;
    int i = t->node;
    bool live = task_[i] == t && !(nodes_[i].flags & NF_DEAD);
    if (task_[i] == t)
        task_[i] = 0;
    /* A result of work cut short by cancel() changes nothing. */
    if (live && !t->stop) {
        if (t->kind == T_SCAN)
            apply_scan(r);
        else
            apply_compare(r);
    }
    pthread_mutex_lock(&mu_);
    t->applied = true;
    release(t);
    pthread_mutex_unlock(&mu_);
}

void DirCompare::apply_scan(Result* r)
{
    int p = r->task->node;
    dirs_read_++;
    if (r->err[0] || r->err[1]) {
        for (int s = 0; s < 2; s++)
            if (r->err[s])
                nodes_[p].side[s].err = r->err[s];
        nodes_[p].flags |= NF_READ;
        own(p, false, true);
        return;
    }
    int first = nnodes_;
    for (int k = 0; k < r->n; k++) {
        int c = add_node(r->names + r->e[k].name, p);
        if (c < 0)
            break;
        nodes_[c].side[0] = r->e[k].side[0];
        nodes_[c].side[1] = r->e[k].side[1];
        nodes_[c].status = r->e[k].status;
    }
    Node& n = nodes_[p];
    n.first = first;
    n.count = nnodes_ - first;
    n.flags |= NF_READ;
    for (int c = first; c < nnodes_; c++)
        classify(c);
    own(p, false, (n.flags & NF_OWN_DIFFER) != 0);
}

void DirCompare::apply_compare(Result* r)
{
    int i = r->task->node;
    int st = r->status;
    if (st == ST_ERROR)
        nodes_[i].side[0].err = r->err[0];
    if (st != ST_PENDING)
        set_leaf_status(i, st);
}

void DirCompare::refresh(int i)
{
    if (i < 0 || i >= nnodes_ || (nodes_[i].flags & NF_DEAD))
        return;
    Node& n = nodes_[i];
    /* Out of the counts, with all under it. */
    add_up(n.parent, -n.pending, -n.differ);
    if (!(n.side[0].kind == EK_DIR || n.side[1].kind == EK_DIR))
        counts_[n.status]--;
    kill_below(i);
    task_[i] = 0;       /* a result on its way is dropped */
    n.first = -1;
    n.count = 0;
    n.pending = n.differ = 0;
    n.flags &= (unsigned char)NF_OPEN;
    n.status = ST_PENDING;
    char pa[k_path], pb[k_path];
    unsigned m[2];
    unsigned long rd[2];
    ttr::Str a = path(0, i), b = path(1, i);
    strcpy(pa, a.c_str());
    strcpy(pb, b.c_str());
    look(pa, i == 0 || opt_.follow_links, &n.side[0], &m[0], &rd[0]);
    look(pb, i == 0 || opt_.follow_links, &n.side[1], &m[1], &rd[1]);
    if (n.side[0].kind == EK_NONE && n.side[1].kind == EK_NONE && i != 0) {
        n.flags |= NF_DEAD;
        return;
    }
    if (!(n.side[0].kind == EK_DIR || n.side[1].kind == EK_DIR))
        n.status = (unsigned char)first_status(n.side[0], n.side[1], m[0], m[1], rd[0], rd[1],
                                               pa, pb, opt_.method);
    classify(i);
}

void DirCompare::wait(int fd)
{
    while (outstanding_ > 0) {
        struct pollfd p;
        p.fd = fd;
        p.events = POLLIN;
        p.revents = 0;
        if (poll(&p, 1, 1000) <= 0)
            continue;
        char buf[64];
        ssize_t k = read(fd, buf, sizeof(buf));
        (void)k;
        bool s;
        drain(&s);
    }
}

} /* namespace ttrm */
